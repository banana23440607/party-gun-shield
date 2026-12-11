-- PARTY GUN SHIELD: 入室者と遊んだ中身の表。時刻はすべてUTC(日本時間は +9時間)
-- 何度流しても同じになるよう、IF NOT EXISTS で作る

-- 遊んだ人(PCに保存した番号ごとに1行)
CREATE TABLE IF NOT EXISTS players (
    player_uuid  CHAR(36)     NOT NULL COMMENT 'ゲームが初回起動時に作ってPCに保存した番号',
    name         VARCHAR(64)  NOT NULL COMMENT '最後に使った名前',
    first_seen   DATETIME     NOT NULL COMMENT '初めて来た時刻',
    last_seen    DATETIME     NOT NULL COMMENT '最後に来た時刻',
    visit_count  INT          NOT NULL DEFAULT 1 COMMENT '来た回数',
    PRIMARY KEY (player_uuid)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 入室1回ごとに1行(いつ・どのアドレスで入っていたか)
CREATE TABLE IF NOT EXISTS sessions (
    id            BIGINT       NOT NULL AUTO_INCREMENT,
    player_uuid   CHAR(36)     NOT NULL,
    name          VARCHAR(64)  NOT NULL COMMENT 'その時の名前',
    room          VARCHAR(32)  NOT NULL COMMENT '合言葉',
    joined_at     DATETIME     NOT NULL,
    left_at       DATETIME     NULL     COMMENT '切れた時刻(入っている間はNULL)',
    private_ip    VARCHAR(45)  NULL     COMMENT 'ゲームが調べて送ってきた、家や学校の中のアドレス',
    global_ip     VARCHAR(45)  NULL     COMMENT 'サーバーから見えた、インターネット側のアドレス',
    net_type      VARCHAR(8)   NULL     COMMENT 'wired / wifi / unknown',
    wifi_signal   TINYINT      NULL     COMMENT 'Wi-Fiの電波(0〜100%)',
    avg_ping_ms   INT          NULL     COMMENT 'いた間のpingの平均',
    game_version  VARCHAR(32)  NULL,
    PRIMARY KEY (id),
    INDEX idx_sessions_player (player_uuid),
    INDEX idx_sessions_joined (joined_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 決着した試合1回ごとに1行
CREATE TABLE IF NOT EXISTS matches (
    id            BIGINT       NOT NULL AUTO_INCREMENT,
    room          VARCHAR(32)  NOT NULL,
    ended_at      DATETIME     NOT NULL,
    winner        ENUM('gun','shield') NOT NULL,
    end_reason    VARCHAR(16)  NOT NULL COMMENT 'capture=拠点制圧 / timeout=時間切れ',
    duration_sec  INT          NOT NULL,
    gun_count     INT          NOT NULL,
    shield_count  INT          NOT NULL,
    cloud_match_id INT         NULL     COMMENT 'Azure SQLから移した試合の番号(移した試合だけ。2026-11-20)',
    PRIMARY KEY (id),
    INDEX idx_matches_ended (ended_at),
    UNIQUE INDEX uq_matches_cloud (cloud_match_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 試合ごとの、1人ずつの成績
CREATE TABLE IF NOT EXISTS match_players (
    id             BIGINT       NOT NULL AUTO_INCREMENT,
    match_id       BIGINT       NOT NULL,
    player_uuid    CHAR(36)     NULL     COMMENT '番号が分からない人(古い版のゲーム)はNULL',
    name           VARCHAR(64)  NOT NULL,
    team           ENUM('gun','shield') NOT NULL,
    kills          INT          NOT NULL DEFAULT 0 COMMENT '撃破(カウンター撃破を含む)',
    shield_breaks  INT          NOT NULL DEFAULT 0,
    parries        INT          NOT NULL DEFAULT 0,
    deaths         INT          NOT NULL DEFAULT 0 COMMENT 'やられた・落ちた回数',
    max_pct        INT          NOT NULL DEFAULT 0 COMMENT '一番溜まったふっとび%',
    PRIMARY KEY (id),
    INDEX idx_mp_match (match_id),
    INDEX idx_mp_player (player_uuid),
    CONSTRAINT fk_mp_match FOREIGN KEY (match_id) REFERENCES matches(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
