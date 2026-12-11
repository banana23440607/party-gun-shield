#include	<cstdint>
#include	"system/Rendering/renderer.h"
#include    "system/UI/DebugUI.h"
#include    "system/Input/CDirectInput.h"
#include    "system/Input/InputDeviceStatus.h"
#include	"system/SceneCore/scenemanager.h"
#include	"system/Core/fpscontrol.h"
#include	"system/Input/Inputmanager.h"
#include	"system/Audio/SoundManager.h"
#include	"system/Network/GameSession.h"	// Botで起動したか(裏にあるBotの窓は描く回数を減らす)
#include	"Application.h"
#include	<cstdio>
#include	<cstdlib>
#include	<chrono>		// update と draw にかかった時間を測る
#include	<algorithm>	// std::max

// 開発用: 環境変数 PGS_FPS_LOG にファイルの道筋を入れて起動すると、1秒ごとに
// 「動かした回数(update)・描いた回数(draw)・いちばん長かったフレーム(ミリ秒)・窓が前にあったか」を書き出す。
// 前にない窓のなめらかさを、目で見た感じではなく数字で確かめるため
namespace FrameStatsLog
{
	FILE* s_file = nullptr;      // 書き出し先(環境変数が無ければnullptrのまま=何もしない)
	bool  s_checked = false;     // 環境変数を見たか(最初の1回だけ見る)
	uint64_t s_elapsedUs = 0;    // 今の1秒の中で過ぎた時間(マイクロ秒)
	int   s_updates = 0;         // 今の1秒の update の回数
	int   s_draws = 0;           // 今の1秒の draw の回数
	uint64_t s_maxFrameUs = 0;   // 今の1秒の中で、いちばん長かったフレーム
	int   s_foregroundFrames = 0;  // 今の1秒の中で、窓が前にあったフレームの数
	int   s_second = 0;          // 何秒目か
	// 処理にかかった時間(最適化の前に「どこが重いか」を測るため)。フレームの長さは60回/秒にそろえる待ち時間も含むので、
	// それとは別に、update と draw の中身にかかった時間だけを足していく
	uint64_t s_updateUs = 0;     // 今の1秒の update にかかった時間の合計
	uint64_t s_drawUs = 0;       // 今の1秒の draw にかかった時間の合計
	uint64_t s_maxUpdateUs = 0;  // 今の1秒の中で、いちばん長かった update
	uint64_t s_maxDrawUs = 0;    // 今の1秒の中で、いちばん長かった draw

	void OnFrame(uint64_t deltaUs, bool drew, uint64_t updateUs, uint64_t drawUs)
	{
		if (!s_checked)
		{
			s_checked = true;
			char* path = nullptr;
			size_t len = 0;
			if (_dupenv_s(&path, &len, "PGS_FPS_LOG") == 0 && path != nullptr)
			{
				fopen_s(&s_file, path, "w");
				if (s_file) fprintf(s_file, "second,updates,draws,max_frame_ms,foreground_frames,avg_update_ms,avg_draw_ms,max_update_ms,max_draw_ms\n");
				free(path);
			}
		}
		if (!s_file) return;
		s_elapsedUs += deltaUs;
		s_updates++;
		if (drew) s_draws++;
		if (deltaUs > s_maxFrameUs) s_maxFrameUs = deltaUs;
		if (GetForegroundWindow() == Application::GetWindow()) s_foregroundFrames++;
		s_updateUs += updateUs;
		s_maxUpdateUs = (std::max)(s_maxUpdateUs, updateUs);
		if (drew)
		{
			s_drawUs += drawUs;
			s_maxDrawUs = (std::max)(s_maxDrawUs, drawUs);
		}
		if (s_elapsedUs >= 1000000)
		{
			const double avgUpdateMs = s_updates > 0 ? s_updateUs / 1000.0 / s_updates : 0.0;  // update 1回の平均(ミリ秒)
			const double avgDrawMs = s_draws > 0 ? s_drawUs / 1000.0 / s_draws : 0.0;          // draw 1回の平均(ミリ秒)
			fprintf(s_file, "%d,%d,%d,%.1f,%d,%.2f,%.2f,%.2f,%.2f\n", ++s_second, s_updates, s_draws, s_maxFrameUs / 1000.0, s_foregroundFrames,
				avgUpdateMs, avgDrawMs, s_maxUpdateUs / 1000.0, s_maxDrawUs / 1000.0);
			s_updateUs = 0; s_drawUs = 0; s_maxUpdateUs = 0; s_maxDrawUs = 0;
			fflush(s_file);
			// 1秒を超えた分は次の1秒に入れる(0に戻すと、超えた分が毎秒こぼれ、行が少しずつ本当の秒からずれるため)。
			// ただし1秒より長く止まった時(起動直後の読み込みなど)の分は持ち越さない(持ち越すと、1フレームしか無い行が何行も続く)
			s_elapsedUs %= 1000000;
			s_updates = 0; s_draws = 0; s_maxFrameUs = 0; s_foregroundFrames = 0;
		}
	}

	// 終わる時: 書き出し先を閉じる(最後の1秒に満たない分は行にしない。閉じることで、書いた行が確実にファイルに残る)
	void Close()
	{
		if (s_file) { fclose(s_file); s_file = nullptr; }
	}
}

// 窓が画面に見えているか。ほかの窓に全部隠れている・画面の外にある時は false。
// 窓の中に5×5=25か所の点(四隅とふちを含む)を取り、その点の一番手前にある窓(WindowFromPoint)が自分なら「見えている」とする。
// 1か所でも自分が見えていれば true(並べた窓が少し重なっていても、見えている所があれば毎フレーム描く)。
// 毎フレーム調べなくても足りるので、15フレーム(約0.25秒)ごとに調べ直し、その間は前の答えを使う
// (・ふちと四隅も見るのは、真ん中だけだと、ふちの細い帯だけ見えている窓を「隠れている」と思うことがあるため
//  ・一番前にある間は「見えている」とし、後ろへ回ったらすぐ調べ直す。一番前の間の古い答えを残すと、
//    後ろへ回った直後にその古い答えを最大15フレーム使ってしまうため)
namespace WindowVisibility
{
	bool s_shown = true;   // 前に調べた答え
	int  s_countdown = 0;  // 次に調べるまでのフレーム数

	bool IsShownOnScreen(HWND hwnd, bool isFront)
	{
		// まだ出していない窓(起動の準備中)は「見えている」として描く。
		// 窓は、見えない所で最初の1枚を描いてから出す(Application::ShowMainWindow、#242)。ところが出す前の窓は
		// WindowFromPoint に映らないので「隠れている」と答え、Botの窓ではその1枚を間引いてしまう。すると重い最初の描画が
		// 窓を出した後にずれ(Debug で窓を出した後に約120msのフレームがあった。その間は何も描かれていない黒い窓)、出した直後の1枚も前の答えを使って間引かれることがある。
		// 調べ直すまでの数も0にして、出した直後のフレームですぐ調べ直す
		if (!IsWindowVisible(hwnd))
		{
			s_countdown = 0;
			return true;
		}
		if (isFront)
		{
			s_shown = true;   // 一番前にあれば見えている
			s_countdown = 0;  // 後ろへ回ったら、次のフレームですぐ調べる
			return true;
		}
		if (--s_countdown > 0) return s_shown;
		s_countdown = 15;

		RECT client{};
		if (!GetClientRect(hwnd, &client)) { s_shown = true; return s_shown; }  // 調べられない時は、描く方(なめらかな方)にしておく
		POINT topLeft{ client.left, client.top };
		POINT bottomRight{ client.right, client.bottom };
		ClientToScreen(hwnd, &topLeft);
		ClientToScreen(hwnd, &bottomRight);
		const LONG w = bottomRight.x - topLeft.x;  // 画面の上での幅
		const LONG h = bottomRight.y - topLeft.y;  // 画面の上での高さ
		s_shown = false;
		constexpr int kGrid = 5;  // 縦横の点の数(0番目と4番目がふち)
		for (int iy = 0; iy < kGrid && !s_shown; iy++)
		{
			for (int ix = 0; ix < kGrid && !s_shown; ix++)
			{
				// ふちの点は窓の中に1ピクセル入れる(ちょうど端の点は隣の窓のものになることがある)
				const LONG px = topLeft.x + (w - 2) * ix / (kGrid - 1) + 1;
				const LONG py = topLeft.y + (h - 2) * iy / (kGrid - 1) + 1;
				const POINT p{ px, py };
				// その点がどのモニターにも無ければ、見えていない(WindowFromPoint はモニターの外の点でも窓を返すので、先に調べる)
				if (MonitorFromPoint(p, MONITOR_DEFAULTTONULL) == nullptr) continue;
				const HWND front = WindowFromPoint(p);                             // その点で一番手前の窓
				if (front && GetAncestor(front, GA_ROOT) == hwnd) s_shown = true;  // 自分の窓(の中の部品)なら見えている
			}
		}
		return s_shown;
	}
}

void gameinit()
{
	// レンダラの初期化
	Renderer::Init();

	// DirectInputの初期化(失敗してもゲームは続ける。キーボード・マウスは押していない扱いになり、画面に知らせを出す)
	if (!CDirectInput::GetInstance().Init(Application::GetHInstance(),
		Application::GetWindow(),
		Application::GetWidth(),
		Application::GetHeight()))
	{
		printf("[Input] キーボード・マウスの読み取りを準備できませんでした\n");
		InputDeviceStatus::SetDirectInputFailed();
	}

	// デバッグUIの初期化
	DebugUI::Init(Renderer::GetDevice(), Renderer::GetDeviceContext());

	// 「デバイスが接続されていません」の知らせ(どの画面でも出すので、シーンではなくここで HUD に載せる)
	DebugUI::RegisterHudFunction([]() { InputDeviceStatus::Draw(); });

	// 音の初期化(効果音を全部読み込む)
	SoundManager::Init();

	// シーンマネージャの初期化
	SceneManager::Init();

	//　シーン選択
	SceneManager::SetCurrentScene("TitleScene");

}

void gameupdate(uint64_t deltatime)
{
	CInputManager::GetInstance().Update();

	// F11キーでボーダレスフルスクリーン⇔通常ウィンドウを切り替える(デバッグ時にWindowsスナップで並べたい時用)
	// (F3 はタイトルの「Azureにすぐつなぐ」に使っているので、全画面の切り替えはブラウザなどと同じF11にしている)
	if (CInputManager::GetInstance().IsKeyTriggered(DIK_F11))
	{
		Application::ToggleBorderless();
	}

	// シーンマネージャの更新
	SceneManager::Update(deltatime);

	// 鳴り終わった音の片付けと、BGMの切り替え(経過時間はマイクロ秒なので秒に直す)
	SoundManager::Update(static_cast<float>(deltatime) / 1000000.0f);

}

void gamedraw(uint64_t deltatime) 
{
	// レンダリング前処理
	Renderer::Begin();

	// シーンマネージャの描画
	SceneManager::Draw(deltatime);

	// 仕上げ: 別の画像に描いた場面を、ふちをなめらかにして輪郭線を足しながら画面へ写す。
	// この後のImGui(HUD・メニュー)は画面に直接描くので、輪郭線は付かない
	Renderer::PostProcess();

	// デバッグUIの描画
	DebugUI::Render();

	// レンダリング後処理
	Renderer::End();
}

void gamedispose() 
{
	// デバッグUIの終了処理
	DebugUI::DisposeUI();

	// シーンマネージャの終了処理
	SceneManager::Dispose();

	// 音の終了処理(シーンが止めた後に、全部の音を片付ける)
	SoundManager::Dispose();

	// レンダラの終了処理
	Renderer::Dispose();

	// PGS_FPS_LOG の書き出し先を閉じる
	FrameStatsLog::Close();
}

void gameloop()
{
	uint64_t delta_time = 0;

	// フレームの待ち時間を計算する
	static FPS fpsrate(65);

	// 前回実行されてからの経過時間を計算する
	delta_time = fpsrate.BeginFrame();

	// 更新処理、描画処理を呼び出す(それぞれにかかった時間を測って、PGS_FPS_LOG に書く)
	using Clock = std::chrono::steady_clock;
	const auto updateBegin = Clock::now();
	gameupdate(delta_time);
	const uint64_t updateUs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - updateBegin).count());
	uint64_t drawUs = 0;  // draw にかかった時間(描かなかったフレームは0)

	// Botを何人も出しても軽く動くようにする。Botで起動した窓(--demo-bot)は1人1つずつ開くので、
	// 人数分だけ描く処理が重なって重くなる。見えていないBotの窓は、kBackgroundDrawEvery フレームに1回だけ描く。
	// 動き・判定・通信(update)はいつも通り毎フレーム進めるので、試合の中身は変わらない。
	// 減らすのは「ほかの窓に全部隠れている・画面の外にある」窓だけ。並べて見えている窓は、前に出ていなくても毎フレーム描く
	// (「前に出ていない窓」を全部減らすと、ランチャーで窓を並べて見せた時に、前の1枚以外が20回/秒になってカクカクするため)
	constexpr int kBackgroundDrawEvery = 3;  // 見えていないBotの窓は3フレームに1回(約20回/秒)描く
	static int s_backgroundFrame = 0;        // 見えていない間のフレームの数
	// (「--draw-every-frame」で起動した時は減らさない。PrintWindowで撮ると、描かなかったフレームは黒く写るため)
	const bool isFront = (GetForegroundWindow() == Application::GetWindow());  // 窓が一番前にあるか
	const bool hiddenBot = GameSession::IsDemoLaunch() && !GameSession::IsDrawEveryFrame()
		&& !WindowVisibility::IsShownOnScreen(Application::GetWindow(), isFront);  // 見えていないBotの窓か
	const bool background = hiddenBot;
	// 最小化している間は描かない(描くと、最小化してもGPU 17.7%・CPU 0.13コア分を使い、出している時と同じだけ
	// 見えない絵を描き続けるため)。動き・通信・音(update)はいつも通り進めるので、戻した時は続きから見える
	const bool minimized = IsIconic(Application::GetWindow()) != FALSE;  // 窓が最小化されているか
	bool drew = false;  // このフレームで描いたか(計測用)
	if (minimized) { /* 描かない */ }
	else if (!background || (++s_backgroundFrame % kBackgroundDrawEvery) == 0)
	{
		const auto drawBegin = Clock::now();
		gamedraw(delta_time);
		drawUs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - drawBegin).count());
		drew = true;
	}

	// 規定時間までWAIT
	fpsrate.EndFrame();

	FrameStatsLog::OnFrame(delta_time, drew, updateUs, drawUs);
}