#pragma once
#include <filesystem>
#include <string>
#include <vector>

// F1のデバッグタブで調整した値を、名前付きでファイル(Assets/Config/tuning.txt)へ保存・読み込みする仕組み。
// 保存しておくと、ゲームを閉じても調整した値が残り、次に起動した時の既定値になる(コードを書き換えなくてよい)。
//
// 使い方: 各タブの持ち主が、調整できる変数を Bind*(持ち主, 名前, 変数のアドレス) で登録する。
// 登録した瞬間に、保存ファイルに同じ名前の値があればその値が変数へ入る(=保存した値が次回の既定値になる)。
// F1ウィンドウ上部の「調整値を保存」で、登録中の全変数をファイルへ書き出す(登録されていない名前の値も消さずに残す)。
// 持ち主(シーン等)が消える時は UnbindOwner で登録を外すこと(消えた変数を指したままにならないように)
namespace TuningStore
{
    // 変数を名前(key)で登録する。ownerは持ち主(外す時の目印)
    void BindFloat(const void* owner, const std::string& key, float* value);
    void BindInt(const void* owner, const std::string& key, int* value);
    void BindBool(const void* owner, const std::string& key, bool* value);
    void BindColor(const void* owner, const std::string& key, float* rgba);  // float4個(RGBA)
    void UnbindOwner(const void* owner);  // ownerが登録した変数を全部外す(今の値は覚えておき、保存の時に書き出す)

    // 登録中の全変数を書き出す。成功したら書き出した先のパスをoutMessageに入れる
    bool Save(std::string& outMessage);

    // 保存先の一覧。実行時の作業フォルダ(ランチャーから起動した時はx64\構成名)に加えて、そこがビルドの出力先なら
    // プロジェクト側のAssetsにも書き出す(gitに入るのはプロジェクト側のため。HUDの配置の保存でも使う)
    std::vector<std::filesystem::path> SaveTargets(const std::filesystem::path& relativePath);

    // 見た目(トゥーン調の陰影・空・霧・模様・ライト)の値を登録し、読み込んだ値をGPUへ送り直す。
    // 試合画面とタイトル画面の両方で使う設定なので、どちらのシーンからも呼ぶ
    void BindLook(const void* owner);
}
