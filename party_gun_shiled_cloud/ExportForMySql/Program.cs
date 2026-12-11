// 今までの試合結果(Azure SQL Database partygun-db の Matches / PlayerResults)を、
// VMのMySQL(partygun の matches / match_players)へ移すためのSQLのファイルを作る道具。
// 使い方: dotnet run -- <書き出すファイル>   (サインインは「az login」した人の身元をそのまま使う。パスワードはどこにも書かない)
// できたファイルをVMへ送り、sudo mysql partygun < ファイル で流す。何度流しても、同じ試合は2回入らない:
//   ・Azure SQLの試合の番号を matches.cloud_match_id に入れ、同じ番号があれば足さない
//   ・VMのMySQLに直接記録し始めた後の試合は両方に入っているので、決着の時刻が3分以内・試合の秒数が同じ試合があれば足さない(Azure SQLの時刻はFunctionsが受け取った時刻なので、1分ほど遅れる)
using System.Globalization;
using System.Text;
using Microsoft.Data.SqlClient;

const string connectionString =
    "Server=tcp:partygun-sql-rh1106.database.windows.net,1433;Database=partygun-db;" +
    "Authentication=Active Directory Default;Encrypt=True;Connect Timeout=120;";

if (args.Length == 0)
{
    Console.Error.WriteLine("書き出すファイルを指定してください");
    return 1;
}

// MySQLの文字列の中に入れられるようにする(\ と ' を逃がす)
static string Q(string s) => "'" + s.Replace("\\", "\\\\").Replace("'", "''") + "'";

// 無料枠のDBは使っていない間は眠っていて、起きるまで1分ほどかかることがあるので待ち時間を長めにしている
await using var connection = new SqlConnection(connectionString);
await connection.OpenAsync();
Console.WriteLine($"接続しました: {connection.DataSource} / {connection.Database}");

var sql = new StringBuilder();
sql.AppendLine("-- Azure SQL(partygun-db)から移した試合結果(" + DateTime.Now.ToString("yyyy-MM-dd HH:mm") + " に書き出し)");
sql.AppendLine("SET NAMES utf8mb4;");
// 移した試合の印(Azure SQLの試合の番号)。無ければ列を足す(MySQL 8.0 は ADD COLUMN IF NOT EXISTS が無いので、手順で確かめる)
sql.AppendLine("SET @has := (SELECT COUNT(*) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'matches' AND COLUMN_NAME = 'cloud_match_id');");
sql.AppendLine("SET @ddl := IF(@has = 0, 'ALTER TABLE matches ADD COLUMN cloud_match_id INT NULL COMMENT ''Azure SQLから移した試合の番号'', ADD UNIQUE INDEX uq_matches_cloud (cloud_match_id)', 'SELECT 1');");
sql.AppendLine("PREPARE s FROM @ddl; EXECUTE s; DEALLOCATE PREPARE s;");
sql.AppendLine("START TRANSACTION;");

int matchCount = 0, playerCount = 0;  // 書き出した数
await using (var cmd = new SqlCommand("SELECT MatchId, PlayedAt, Winner, EndReason, DurationSec, GunCount, ShieldCount, RoomCode FROM dbo.Matches ORDER BY MatchId", connection))
await using (var r = await cmd.ExecuteReaderAsync())
{
    while (await r.ReadAsync())
    {
        var id = r.GetInt32(0);
        var playedAt = r.GetDateTime(1).ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture);  // UTC のまま
        var winner = r.GetByte(2) == 0 ? "gun" : "shield";
        var duration = r.GetInt32(4);
        sql.AppendLine(
            "INSERT INTO matches (room, ended_at, winner, end_reason, duration_sec, gun_count, shield_count, cloud_match_id) " +
            $"SELECT {Q(r.GetString(7))}, {Q(playedAt)}, {Q(winner)}, {Q(r.GetString(3))}, {duration}, {r.GetByte(5)}, {r.GetByte(6)}, {id} FROM DUAL " +
            $"WHERE NOT EXISTS (SELECT 1 FROM matches WHERE cloud_match_id = {id}) " +
            $"AND NOT EXISTS (SELECT 1 FROM matches WHERE cloud_match_id IS NULL AND duration_sec = {duration} AND ABS(TIMESTAMPDIFF(SECOND, ended_at, {Q(playedAt)})) <= 180);");
        matchCount++;
    }
}
await using (var cmd = new SqlCommand("SELECT MatchId, PlayerName, Team, Kills, ShieldBreaks, Parries, Deaths FROM dbo.PlayerResults ORDER BY PlayerResultId", connection))
await using (var r = await cmd.ExecuteReaderAsync())
{
    while (await r.ReadAsync())
    {
        var matchId = r.GetInt32(0);
        var team = r.GetByte(2) == 0 ? "gun" : "shield";
        // 試合を今回足した時だけ、その試合の成績を足す(試合の行が、移した印の付いた行として新しくできた時)
        sql.AppendLine(
            "INSERT INTO match_players (match_id, player_uuid, name, team, kills, shield_breaks, parries, deaths, max_pct) " +
            $"SELECT m.id, NULL, {Q(r.GetString(1))}, {Q(team)}, {r.GetInt32(3)}, {r.GetInt32(4)}, {r.GetInt32(5)}, {r.GetInt32(6)}, 0 " +
            $"FROM matches m WHERE m.cloud_match_id = {matchId} " +
            "AND NOT EXISTS (SELECT 1 FROM match_players p WHERE p.match_id = m.id AND p.name = " + Q(r.GetString(1)) + " AND p.team = " + Q(team) + ");");
        playerCount++;
    }
}
sql.AppendLine("COMMIT;");
sql.AppendLine("SELECT COUNT(*) AS `移した試合の数` FROM matches WHERE cloud_match_id IS NOT NULL;");

await File.WriteAllTextAsync(args[0], sql.ToString(), new UTF8Encoding(false));
Console.WriteLine($"書き出しました: {args[0]}(試合 {matchCount} 件・成績 {playerCount} 人分)");
return 0;
