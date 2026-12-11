#pragma once
//==============================================================================
// Inputmanager.h
//   キーボード・マウス(CDirectInput)とパッド(CGamepad)の入力を、毎フレームまとめて読む所
//
//   できること:
//     ・キー/マウスボタンが「押されているか」を調べる
//     ・キーを「押した瞬間」「離した瞬間」を調べる
//     ・マウスの動いた量(視点を回すのに使う)
//     ・最後に触ったのがパッドか、キーボード・マウスか(画面のボタン表示を合わせるのに使う)
//   (押していた時間も KeyInfo に数えているが、今は外から読む関数は無い)
//
//   使い方:
//     1) ゲーム初期化時に CDirectInput::GetInstance().Init(...) を呼ぶ
//     2) 毎フレーム先頭で CInputManager::GetInstance().Update() を呼ぶ(パッドもここで読む)
//     3) あとは IsKeyPressed / IsKeyTriggered などを呼ぶだけ
//==============================================================================
#include "CDirectInput.h"
#include <windows.h>
#include "CGamepad.h"
#include "InputDeviceStatus.h"

class CInputManager {
public:
	//--------------------------------------------------------------------------
	// マウスボタンの番号(数字を直接書かずに済むように、名前を付けたもの)
	//--------------------------------------------------------------------------
	enum MouseButton {
		MOUSE_LEFT = 0,	// マウス左ボタン
		MOUSE_RIGHT = 1,	// マウス右ボタン
		MOUSE_CENTER = 2,	// マウス中央ボタン（ホイールクリック）
	};

private:
	//--------------------------------------------------------------------------
	// 1 つのキー or ボタンの状態をまとめた構造体
	//--------------------------------------------------------------------------
	struct KeyInfo {
		bool  isPressed = false;	// 現在押されているか
		bool  wasPressed = false;	// 1 フレーム前に押されていたか
	};

	KeyInfo m_keys[256]{};			// キーボード 256 個分
	KeyInfo m_mouseButtons[8]{};	// マウスボタン 8 個分（使うのは左右中の 3 個）
	bool    m_padLastUsed = false;	// 最後に触ったのがパッドか(false ならキーボード・マウス)

	// シングルトンなので外からの生成は禁止
	CInputManager() = default;

	//--------------------------------------------------------------------------
	// 1 つのキー情報を更新する内部処理
	//--------------------------------------------------------------------------
	void UpdateKeyInfo(KeyInfo& info, bool nowPressed) {
		info.wasPressed = info.isPressed;  // 前フレームの押下状態を保存
		info.isPressed = nowPressed;
	}

public:
	// コピー・ムーブ禁止
	CInputManager(const CInputManager&) = delete;
	CInputManager& operator=(const CInputManager&) = delete;
	CInputManager(CInputManager&&) = delete;
	CInputManager& operator=(CInputManager&&) = delete;

	//--------------------------------------------------------------------------
	// インスタンス取得
	//--------------------------------------------------------------------------
	static CInputManager& GetInstance() {
		static CInputManager instance;
		return instance;
	}

	//==========================================================================
	// 毎フレーム先頭で必ず呼ぶ更新処理
	//==========================================================================
	void Update() {
		CDirectInput& di = CDirectInput::GetInstance();

		// DirectInput からキー/マウス状態を取得
		di.GetKeyBuffer();
		di.GetMouseState();

		const DWORD now = GetTickCount();

		// ----- キーボード 256 個の状態を一括更新 -----
		for (int i = 0; i < 256; ++i) {
			bool pressed = di.CheckKeyBuffer(i);
			UpdateKeyInfo(m_keys[i], pressed);
		}

		// ----- マウス左右中 3 ボタンを更新 -----
		UpdateKeyInfo(m_mouseButtons[MOUSE_LEFT], di.GetMouseLButtonCheck());
		UpdateKeyInfo(m_mouseButtons[MOUSE_RIGHT], di.GetMouseRButtonCheck());
		UpdateKeyInfo(m_mouseButtons[MOUSE_CENTER], di.GetMouseCButtonCheck());

		// ----- Xboxのパッド -----
		CGamepad& pad = CGamepad::GetInstance();
		pad.Update(now);
		InputDeviceStatus::Update(now);  // 遊べる機器がつながっているか(無ければ画面に知らせる)

		// 最後に触ったのがパッドか、キーボード・マウスか(画面のボタン表示をどちらに合わせるか)
		bool keyboardTouched = (di.GetMouseDeltaX() != 0 || di.GetMouseDeltaY() != 0);  // マウスを動かした
		for (int i = 0; i < 256 && !keyboardTouched; ++i) {
			if (m_keys[i].isPressed && !m_keys[i].wasPressed) keyboardTouched = true;  // キーを押した
		}
		for (int i = 0; i < 3 && !keyboardTouched; ++i) {
			if (m_mouseButtons[i].isPressed && !m_mouseButtons[i].wasPressed) keyboardTouched = true;  // クリックした
		}
		if (pad.WasTouchedThisFrame()) m_padLastUsed = true;
		else if (keyboardTouched) m_padLastUsed = false;
	}

	//==========================================================================
	// 【パッド】最後に触ったのがパッドならtrue(画面のボタン表示を、パッドのボタン名に切り替えるのに使う)
	//==========================================================================
	bool IsPadLastUsed() const { return m_padLastUsed; }

	//==========================================================================
	// 【キーボード】判定関数
	//   keyCode には DIK_A, DIK_SPACE, DIK_RETURN などの DirectInput キー定数を渡す
	//==========================================================================

	// キーが押されているか（押しっぱなし状態で true を返し続ける）
	bool IsKeyPressed(int keyCode) const {
		if (keyCode < 0 || keyCode >= 256) return false;
		return m_keys[keyCode].isPressed;
	}

	// 押した瞬間だけ true（押下トリガー）
	bool IsKeyTriggered(int keyCode) const {
		if (keyCode < 0 || keyCode >= 256) return false;
		return m_keys[keyCode].isPressed && !m_keys[keyCode].wasPressed;
	}

	// 離した瞬間だけ true（離しトリガー）
	bool IsKeyReleased(int keyCode) const {
		if (keyCode < 0 || keyCode >= 256) return false;
		return !m_keys[keyCode].isPressed && m_keys[keyCode].wasPressed;
	}



	//==========================================================================
	// 【マウスボタン】判定関数
	//==========================================================================
	// マウスのボタンが押されているか(押しっぱなしの間 true を返し続ける)
	bool  IsMousePressed(MouseButton btn) const { return  m_mouseButtons[btn].isPressed && true; }

	//==========================================================================
// 【マウス相対移動量】（視点操作用。フレーム間にどれだけ動いたか）
//==========================================================================
	long GetMouseDeltaX() const { return CDirectInput::GetInstance().GetMouseDeltaX(); }
	long GetMouseDeltaY() const { return CDirectInput::GetInstance().GetMouseDeltaY(); }
};
