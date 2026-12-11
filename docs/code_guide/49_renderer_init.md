# 49 描画の準備(Renderer::Init)を、作る物ごとに分ける

(2026-12-02、ブランチ `refactor/split-renderer-init`)

## 1. 何をする関数か

起動した時に1回だけ呼ばれ、DirectX 11 で絵を描くための物を全部作ります。前は約193行の1つの関数でした。

## 2. 分けた形

```cpp
void Renderer::Init()
{
    CreateDeviceAndSwapChain();   // デバイス(GPU とのやり取り役)・スワップチェーン(画面に出す画像の入れ替え)
    CreateSceneTargets(幅, 高さ);  // 場面を描く画像(ふちをなめらかにする MSAA)と深度(前からある関数)
    (場面を描く画像を描き先にする)
    SetFullViewport(幅, 高さ);     // 画面全体を描く範囲にする
    CreateRasterAndBlendStates(); // 裏面を描かない設定・混ぜ方(混ぜない・半透明・加算・減算)
    CreateDepthStates();          // 深度を使う・使わない・比べるが書かない
    CreateDefaultSampler();       // テクスチャの読み方
    CreateConstantBuffers();      // シェーダーへ値を渡す入れ物(行列3つ・マテリアル・ライト・見た目)
    InitLightAndMaterial();       // 最初のライトとマテリアル
    SetStyle(DefaultStyle());     // 見た目の既定(おもちゃ箱・ジオラマ風)
    CreatePostAndShadow();        // 仕上げの輪郭線と、本物の影(前からある関数)
}
```

### 同じ物を1つに: 描く範囲(SetFullViewport)

「画面全体を描く範囲にする」6行が、起動時(`Init`)とウィンドウの大きさが変わった時(`Resize`)の2か所に同じ形で書いてありました。
`SetFullViewport(幅, 高さ)` にして、両方から呼ぶようにしました。

### 見た目の既定(DefaultStyle)

空の色・霧・トゥーンの段数・ポップ柄など、見た目の既定の値(約25個)は「値を作って返すだけ」の関数にしました。
F1 の「見た目」で保存した値があれば、後でそちらが入ります([43](43_bind_tuning.md))。

## 3. 1つだけ順番を変えた所

前は「見た目」の定数バッファ(入れ物)だけ、ライトとマテリアルを入れた **後** に作っていました。
入れ物は全部 `CreateConstantBuffers` でまとめて作るようにしたので、ライトとマテリアルより **前** に作るようになりました。
入れ物を作るだけで、中身を入れる(`SetStyle`)のは前と同じく最後の方なので、結果は同じです。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe でタイトル画面(1段目・2段目)を撮って並べた。空の色・トゥーン調の陰影・輪郭線・影・半透明の板が同じに出た(カメラの位置は模擬戦の出し物しだいで毎回違う)

## 5. 追記: 速い GPU を選ぶ(2026-12-11、ブランチ `fix/pick-fast-gpu`)

### 何が起きたか

友達の PC で配布物を開いてもらったら、fps が大きく落ちて快適に遊べませんでした。サーバーとの通信は 10ms で良好だったので、原因は描画の側です。

ノート PC には GPU が2つある物がよくあります。

| GPU | 特徴 |
|---|---|
| 内蔵 GPU(CPU の中にある) | 電気を食わないが、遅い |
| 外付け GPU(NVIDIA・AMD) | 速いが、電気を食う |

Windows とドライバーは、何も言われなければ電気を食わない **内蔵 GPU** で動かす事が多いです。
前の `CreateDeviceAndSwapChain` は `D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, …)` で GPU を選ばずに作っていたので、弱い内蔵 GPU で描いていたと考えられます。
遊ぶ人に Windows のグラフィックの設定を変えてもらえば直りますが、「わざわざ設定しないで、そのまま遊べる」様にしたいので、exe の側で直しました。

### 直した事(2つ。どちらか片方が効けば速い GPU で動く)

1. **exe に印を入れる**(`main.cpp`)
   `NvOptimusEnablement` と `AmdPowerXpressRequestHighPerformance` を 1 にして、exe の外へ出します(`__declspec(dllexport)`)。
   NVIDIA と AMD のドライバーは、exe がこの名前の値を出していれば外付け GPU で動かします。市販のゲームも入れている印です。
2. **デバイスを作る時に GPU を自分で選ぶ**(`renderer.cpp`)
   `IDXGIFactory6::EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, …)` は GPU を速い順に並べてくれるので、その1番目(CPU で描く物は飛ばす)でデバイスを作ります。
   - GPU を渡す時は、ドライバーの種類を `D3D_DRIVER_TYPE_UNKNOWN` にする決まりがあります。
   - `IDXGIFactory6` が無い古い Windows や、選んだ GPU で作れなかった時は、前と同じ既定の GPU で作ります。
   - スワップチェーンの作り方(`BufferCount`・`Present(1,0)` など)は変えていません。
   - 引き換えに、遊ぶ人が Windows の設定でわざと「省電力(内蔵 GPU)」にしていても、速い GPU で動きます。

起動すると、どの GPU を選んだかを1行出します(MSAA の行と同じ形)。開発の PC では次の様に出ました。

```
[Renderer] GPU: NVIDIA GeForce RTX 3050 6GB Laptop GPU(専用メモリ 6002 MB・速い GPU を選んだ)
[Renderer] MSAA: 4 サンプル
```

印が exe に入っているかは `dumpbin /exports party_gun_shiled.exe` で見られます(`NvOptimusEnablement` と `AmdPowerXpressRequestHighPerformance` の2つが出ます)。

デバイスを作れなかった時は、前は空のスワップチェーンを使って落ちていましたが、今は例外を投げ、`main` が理由をログに残して終わります。

ランチャーは文字とボタンだけで軽いので、既定の GPU のままにしています。
