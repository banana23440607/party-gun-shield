-- PARTY GUN SHIELD: 日本語で見るための「ビュー」。
-- 元の表(players / sessions / matches / match_players)はゲームのサーバーが書くので英語のまま。
-- ビューは「見え方だけを変えた表」で、中身は元の表そのもの(データを写していないので、すぐに最新が見える)。
-- 名前と列を日本語にし、時刻はUTCから日本時間(+9時間)に直し、wired/gun などの値も日本語にする。
-- 何度流してもよいよう CREATE OR REPLACE で作る(VMで: sudo mysql partygun < views_ja.sql)

-- 表そのものにも、日本語の説明を付けておく(SHOW TABLE STATUS の Comment に出る)
ALTER TABLE players       COMMENT = '遊んだ人(PCの番号ごとに1行)';
ALTER TABLE sessions      COMMENT = '入室の記録(入るたびに1行)';
ALTER TABLE matches       COMMENT = '決着した試合(1試合1行)';
ALTER TABLE match_players COMMENT = '試合ごとの1人ずつの成績';

CREATE OR REPLACE VIEW `入室記録` AS
SELECT
    s.id                                                   AS `番号`,
    s.name                                                 AS `名前`,
    DATE_FORMAT(s.joined_at + INTERVAL 9 HOUR, '%Y/%m/%d %H:%i:%s') AS `入った時刻`,
    DATE_FORMAT(s.left_at   + INTERVAL 9 HOUR, '%Y/%m/%d %H:%i:%s') AS `出た時刻`,
    TIMESTAMPDIFF(MINUTE, s.joined_at, s.left_at)          AS `いた分数`,
    s.private_ip                                           AS `家や学校の中のアドレス`,
    s.global_ip                                            AS `インターネット側のアドレス`,
    CASE s.net_type WHEN 'wired' THEN '有線' WHEN 'wifi' THEN 'Wi-Fi' ELSE '不明' END AS `回線`,
    s.wifi_signal                                          AS `Wi-Fiの電波`,
    s.avg_ping_ms                                          AS `ping平均`,
    s.room                                                 AS `合言葉`,
    s.game_version                                         AS `ゲームの版`,
    LEFT(s.player_uuid, 8)                                 AS `PCの番号`
FROM sessions s;

CREATE OR REPLACE VIEW `遊んだ人` AS
SELECT
    p.name                                                 AS `名前`,
    p.visit_count                                          AS `来た回数`,
    DATE_FORMAT(p.first_seen + INTERVAL 9 HOUR, '%Y/%m/%d %H:%i') AS `初めて来た時刻`,
    DATE_FORMAT(p.last_seen  + INTERVAL 9 HOUR, '%Y/%m/%d %H:%i') AS `最後に来た時刻`,
    LEFT(p.player_uuid, 8)                                 AS `PCの番号`
FROM players p;

CREATE OR REPLACE VIEW `試合` AS
SELECT
    m.id                                                   AS `試合の番号`,
    DATE_FORMAT(m.ended_at + INTERVAL 9 HOUR, '%Y/%m/%d %H:%i') AS `終わった時刻`,
    CASE m.winner WHEN 'gun' THEN '銃側' ELSE '盾側' END   AS `勝ち`,
    CASE m.end_reason WHEN 'capture' THEN '拠点制圧' WHEN 'timeout' THEN '時間切れ' ELSE m.end_reason END AS `終わり方`,
    m.duration_sec                                         AS `試合の秒数`,
    m.gun_count                                            AS `銃側の人数`,
    m.shield_count                                         AS `盾側の人数`,
    m.room                                                 AS `合言葉`
FROM matches m;

CREATE OR REPLACE VIEW `試合の成績` AS
SELECT
    mp.match_id                                            AS `試合の番号`,
    mp.name                                                AS `名前`,
    CASE mp.team WHEN 'gun' THEN '銃側' ELSE '盾側' END    AS `陣営`,
    mp.kills                                               AS `撃破`,
    mp.shield_breaks                                       AS `盾破壊`,
    mp.parries                                             AS `パリィ`,
    mp.deaths                                              AS `やられた`,
    mp.max_pct                                             AS `一番のふっとび%`,
    LEFT(mp.player_uuid, 8)                                AS `PCの番号`
FROM match_players mp;
