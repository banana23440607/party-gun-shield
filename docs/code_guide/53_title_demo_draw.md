# 53 タイトルの模擬戦を描く所(TitleScene::DrawBackgroundDemo)を、描く物ごとに分ける

(2026-12-02、ブランチ `refactor/split-title-demo-draw`)

タイトル画面の後ろでは、Bot どうしの模擬戦が動いています([17](17_title_demo.md))。
その **描く** 所は約162行の1つの関数でした。描く物ごとに分けました。描く順は前と同じです。

```cpp
void TitleScene::DrawBackgroundDemo(uint64_t delta)
{
    DrawDemoShadowPass();  // 本物の影: 太陽から見た深度に、マップとBotを描いておく
    m_camera.Draw();
    DrawDemoArena();       // 空・マップ・空の飾り・足元の丸い影
    DrawDemoBullets();     // 弾(飴玉)
    DrawDemoBots();        // Bot(陣営の色の輪郭線と本体)
    DrawDemoHeldItems();   // 手に持った銃・盾
    DrawDemoPillars();     // 参加・退出の光の柱(加算合成なので一番最後)
}
```

## Bot の描く位置(DemoBotWorld)

前は関数の中のラムダ `botWorld` で、影・本体・持ち物の3つの所で使っていました。部品に分けたので、
`DemoBotWorld(Bot, 行列)` という関数にしました(この中で使う値は Bot の値だけなので、`static`)。

参加する時は上から降りてきて(高さが2乗で減る)、退出する時はその場で縮み、落とし穴に落ちたら0.6秒で沈みながら縮みます。
縮みきった時は `false` を返し、描きません。

## 描く順が大事な所

- **影を先に**: 太陽から見た深度(シャドウマップ)を先に作っておき、その後の地面・壁・Bot が影を受ける
- **光の柱は最後**: 加算合成(明るさを足す)なので、後ろの物を描き終えてから重ねる。深度は普通に比べるので、壁の向こうの柱は隠れる

## 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe でタイトル画面を撮って並べた。後の画面にも、影・Bot の陣営の色の輪郭線・手に持った盾・参加してくる Bot の光の柱(右上の水色の柱)・足元の丸い影が出ていた
