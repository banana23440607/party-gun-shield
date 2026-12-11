-- 試合結果を残すDB(Azure SQL Database partygun-db)の表
-- 何度流しても同じ結果になるように、無い時だけ作る

-- 試合1回分
IF OBJECT_ID(N'dbo.Matches', N'U') IS NULL
BEGIN
    CREATE TABLE dbo.Matches
    (
        MatchId      INT IDENTITY(1, 1) NOT NULL CONSTRAINT PK_Matches PRIMARY KEY,
        PlayedAt     DATETIME2(0) NOT NULL CONSTRAINT DF_Matches_PlayedAt DEFAULT SYSUTCDATETIME(),  -- 決着した時刻(UTC)
        Winner       TINYINT      NOT NULL,  -- 勝った陣営(0=銃の陣営 1=盾の陣営)
        EndReason    NVARCHAR(16) NOT NULL,  -- 決着の理由(capture=拠点制圧 / timeout=時間切れ)
        DurationSec  INT          NOT NULL,  -- 動けるようになってから決着までの秒数
        GunCount     TINYINT      NOT NULL,  -- 銃の陣営の人数
        ShieldCount  TINYINT      NOT NULL,  -- 盾の陣営の人数
        RoomCode     NVARCHAR(8)  NOT NULL   -- 遊んだ部屋の合言葉
    );
END;

-- 試合1回分の、1人ずつの成績
IF OBJECT_ID(N'dbo.PlayerResults', N'U') IS NULL
BEGIN
    CREATE TABLE dbo.PlayerResults
    (
        PlayerResultId INT IDENTITY(1, 1) NOT NULL CONSTRAINT PK_PlayerResults PRIMARY KEY,
        MatchId        INT          NOT NULL CONSTRAINT FK_PlayerResults_Matches REFERENCES dbo.Matches (MatchId) ON DELETE CASCADE,
        PlayerName     NVARCHAR(32) NOT NULL,
        Team           TINYINT      NOT NULL,  -- 0=銃の陣営 1=盾の陣営
        Kills          INT          NOT NULL,  -- 撃破(カウンター撃破を含む)
        ShieldBreaks   INT          NOT NULL,  -- 盾破壊
        Parries        INT          NOT NULL,  -- パリィ
        Deaths         INT          NOT NULL   -- やられた回数
    );
    -- ランキングは名前ごとに集計するので、名前で引けるようにしておく
    CREATE INDEX IX_PlayerResults_PlayerName ON dbo.PlayerResults (PlayerName);
END;
