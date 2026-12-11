#pragma once

struct aiAnimation;
class CAnimationMeshBlender;

// アニメーションのクリップを「何に使うか」で探す関数(名前の完全一致ではなく、決まった言葉を含む物を優先順に探す)。
// モデルごとにクリップの名前が違う(KenneyのMini Charactersは「walk」「attack-melee-right」、
// Quaterniusのモンスターは「CharacterArmature|Flying_Idle」「CharacterArmature|Idle」など)ので、
// どのモデルを選んでも同じコードで、待機・ダッシュ・倒れるなどのクリップを見つけられるようにする
namespace AnimClipFinder
{
    // 待機モーション。名前に "idle" を含むクリップ。無ければ一番長いクリップ(待機ループは長い傾向)、それも無ければ先頭
    aiAnimation* FindIdle(CAnimationMeshBlender* mesh);

    // 高速移動(ダッシュ)モーション。fast / sprint / dash / run / fly / walk / move の優先順で、
    // "idle" を含むものは除外して探す。何も無ければ FindIdle にフォールバック(演出が無くても止まらないように)
    aiAnimation* FindDash(CAnimationMeshBlender* mesh);

    // 撃破された時の倒れるモーション。名前に death / die / dead を含むクリップ。無ければ nullptr
    aiAnimation* FindDeath(CAnimationMeshBlender* mesh);

    // 歩きモーション。walk / move の順で、"idle" を含むものは除外して探す。
    // 無ければ nullptr(Flyingのように歩きが無いモデルは、呼び出し側が速く飛ぶモーションを遅めに流して代わりにする)
    aiAnimation* FindWalk(CAnimationMeshBlender* mesh);

    // 被弾した瞬間のモーション(hitreact / hitrecieve / hit)。無ければ nullptr
    aiAnimation* FindHitReact(CAnimationMeshBlender* mesh);

    // 突進で使う、体ごとぶつかるモーション(headbutt / punch / bite / attack-melee / kick)。無ければ nullptr
    aiAnimation* FindAttack(CAnimationMeshBlender* mesh);
}
