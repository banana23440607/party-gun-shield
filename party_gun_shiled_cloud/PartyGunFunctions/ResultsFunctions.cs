// 試合結果を受け取る・戦績を返す・戦績ページを返す、の3つの入口
using System.Net;
using System.Reflection;
using System.Text.Json;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Azure.Functions.Worker.Http;
using Microsoft.Data.SqlClient;
using Microsoft.Extensions.Logging;

namespace PartyGunFunctions;

// サーバーが試合の決着の時に送ってくる結果
public sealed record MatchResultRequest(
    string RoomCode,
    int Winner,          // 0=銃の陣営 1=盾の陣営
    string EndReason,    // capture / timeout
    int DurationSec,
    int GunCount,
    int ShieldCount,
    List<PlayerResultRequest> Players);

public sealed record PlayerResultRequest(string Name, int Team, int Kills, int ShieldBreaks, int Parries, int Deaths);

public sealed class ResultsFunctions(ILogger<ResultsFunctions> logger)
{
    // 名前は小文字で始まるJSON(roomCode など)で受け取り、返す
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    // DBの接続先。Azureの上ではFunctionsの身元(マネージドID)で入るので、パスワードは持たない
    private static string ConnectionString =>
        Environment.GetEnvironmentVariable("SqlConnectionString")
        ?? throw new InvalidOperationException("SqlConnectionString が設定されていません");

    // 無料枠のDBは使っていない間は眠っていて、起きている途中はこの番号のエラーになる
    private static bool IsWakingUp(SqlException e) => e.Number is 40613 or 40197 or 40501;

    // --- 試合結果を受け取って残す(サーバーだけが使うので、鍵(関数キー)が無いと呼べない) ---
    [Function("PostResult")]
    public async Task<HttpResponseData> PostResult(
        [HttpTrigger(AuthorizationLevel.Function, "post", Route = "results")] HttpRequestData req)
    {
        MatchResultRequest? body;
        try
        {
            body = await JsonSerializer.DeserializeAsync<MatchResultRequest>(req.Body, Json);
        }
        catch (JsonException)
        {
            return await Text(req, HttpStatusCode.BadRequest, "JSONとして読めません");
        }

        // 明らかにおかしい値は残さない(人数・陣営・数の範囲)
        var problem = Validate(body);
        if (problem is not null)
        {
            return await Text(req, HttpStatusCode.BadRequest, problem);
        }

        try
        {
            await using var connection = new SqlConnection(ConnectionString);
            await connection.OpenAsync();
            // 試合と人ごとの成績は、どちらかだけが残らないよう1つのトランザクションで入れる
            await using var transaction = (SqlTransaction)await connection.BeginTransactionAsync();

            await using var insertMatch = new SqlCommand(
                "INSERT INTO dbo.Matches (Winner, EndReason, DurationSec, GunCount, ShieldCount, RoomCode) " +
                "OUTPUT INSERTED.MatchId VALUES (@winner, @reason, @duration, @gun, @shield, @room);",
                connection, transaction);
            insertMatch.Parameters.AddWithValue("@winner", body!.Winner);
            insertMatch.Parameters.AddWithValue("@reason", body.EndReason);
            insertMatch.Parameters.AddWithValue("@duration", body.DurationSec);
            insertMatch.Parameters.AddWithValue("@gun", body.GunCount);
            insertMatch.Parameters.AddWithValue("@shield", body.ShieldCount);
            insertMatch.Parameters.AddWithValue("@room", body.RoomCode);
            var matchId = (int)(await insertMatch.ExecuteScalarAsync())!;

            foreach (var p in body.Players)
            {
                await using var insertPlayer = new SqlCommand(
                    "INSERT INTO dbo.PlayerResults (MatchId, PlayerName, Team, Kills, ShieldBreaks, Parries, Deaths) " +
                    "VALUES (@match, @name, @team, @kills, @breaks, @parries, @deaths);",
                    connection, transaction);
                insertPlayer.Parameters.AddWithValue("@match", matchId);
                insertPlayer.Parameters.AddWithValue("@name", p.Name);
                insertPlayer.Parameters.AddWithValue("@team", p.Team);
                insertPlayer.Parameters.AddWithValue("@kills", p.Kills);
                insertPlayer.Parameters.AddWithValue("@breaks", p.ShieldBreaks);
                insertPlayer.Parameters.AddWithValue("@parries", p.Parries);
                insertPlayer.Parameters.AddWithValue("@deaths", p.Deaths);
                await insertPlayer.ExecuteNonQueryAsync();
            }
            await transaction.CommitAsync();

            logger.LogInformation("試合 {MatchId} を残しました({Count}人)", matchId, body.Players.Count);
            var response = req.CreateResponse(HttpStatusCode.Created);
            await response.WriteAsJsonAsync(new { matchId });
            return response;
        }
        catch (SqlException e) when (IsWakingUp(e))
        {
            // サーバーは少し待ってから送り直す
            return await Text(req, HttpStatusCode.ServiceUnavailable, "DBが起きている途中です。少し待って送り直してください");
        }
    }

    // --- 戦績(最近の試合とランキング)を返す(誰でも見られる) ---
    [Function("GetStats")]
    public async Task<HttpResponseData> GetStats(
        [HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "stats")] HttpRequestData req)
    {
        try
        {
            await using var connection = new SqlConnection(ConnectionString);
            await connection.OpenAsync();

            // 最近の20試合と、その試合の全員の成績
            var matches = new List<object>();
            await using (var command = new SqlCommand(
                "SELECT TOP (20) MatchId, PlayedAt, Winner, EndReason, DurationSec, GunCount, ShieldCount " +
                "FROM dbo.Matches ORDER BY MatchId DESC;" +
                "SELECT pr.MatchId, pr.PlayerName, pr.Team, pr.Kills, pr.ShieldBreaks, pr.Parries, pr.Deaths " +
                "FROM dbo.PlayerResults pr " +
                "WHERE pr.MatchId IN (SELECT TOP (20) MatchId FROM dbo.Matches ORDER BY MatchId DESC) " +
                "ORDER BY pr.MatchId DESC, pr.Team, pr.Kills DESC;", connection))
            await using (var reader = await command.ExecuteReaderAsync())
            {
                var rows = new List<(int Id, DateTime PlayedAt, int Winner, string Reason, int Duration, int Gun, int Shield)>();
                while (await reader.ReadAsync())
                {
                    rows.Add((reader.GetInt32(0), reader.GetDateTime(1), reader.GetByte(2), reader.GetString(3),
                        reader.GetInt32(4), reader.GetByte(5), reader.GetByte(6)));
                }
                await reader.NextResultAsync();
                var players = new List<(int MatchId, object Player)>();
                while (await reader.ReadAsync())
                {
                    players.Add((reader.GetInt32(0), new
                    {
                        name = reader.GetString(1),
                        team = (int)reader.GetByte(2),
                        kills = reader.GetInt32(3),
                        shieldBreaks = reader.GetInt32(4),
                        parries = reader.GetInt32(5),
                        deaths = reader.GetInt32(6),
                    }));
                }
                foreach (var m in rows)
                {
                    matches.Add(new
                    {
                        matchId = m.Id,
                        playedAt = DateTime.SpecifyKind(m.PlayedAt, DateTimeKind.Utc),
                        winner = m.Winner,
                        endReason = m.Reason,
                        durationSec = m.Duration,
                        gunCount = m.Gun,
                        shieldCount = m.Shield,
                        players = players.Where(p => p.MatchId == m.Id).Select(p => p.Player).ToList(),
                    });
                }
            }

            // 名前ごとのランキング。点数は試合の戦績の表と同じ(撃破2点・盾破壊1点・パリィ1点)
            var ranking = new List<object>();
            await using (var command = new SqlCommand(
                "SELECT TOP (20) pr.PlayerName, COUNT(*) AS Matches, " +
                "SUM(CASE WHEN m.Winner = pr.Team THEN 1 ELSE 0 END) AS Wins, " +
                "SUM(pr.Kills) AS Kills, SUM(pr.ShieldBreaks) AS ShieldBreaks, SUM(pr.Parries) AS Parries, SUM(pr.Deaths) AS Deaths, " +
                "SUM(pr.Kills * 2 + pr.ShieldBreaks + pr.Parries) AS Score " +
                "FROM dbo.PlayerResults pr JOIN dbo.Matches m ON m.MatchId = pr.MatchId " +
                "GROUP BY pr.PlayerName ORDER BY Score DESC, Wins DESC;", connection))
            await using (var reader = await command.ExecuteReaderAsync())
            {
                while (await reader.ReadAsync())
                {
                    ranking.Add(new
                    {
                        name = reader.GetString(0),
                        matches = reader.GetInt32(1),
                        wins = reader.GetInt32(2),
                        kills = reader.GetInt32(3),
                        shieldBreaks = reader.GetInt32(4),
                        parries = reader.GetInt32(5),
                        deaths = reader.GetInt32(6),
                        score = reader.GetInt32(7),
                    });
                }
            }

            var response = req.CreateResponse(HttpStatusCode.OK);
            await response.WriteAsJsonAsync(new { matches, ranking });
            return response;
        }
        catch (SqlException e) when (IsWakingUp(e))
        {
            // ページは少し待ってから読み直す
            return await Text(req, HttpStatusCode.ServiceUnavailable, "DBが起きている途中です");
        }
    }

    // --- 戦績ページ(上のGetStatsを読んで表にする) ---
    [Function("Board")]
    public async Task<HttpResponseData> Board(
        [HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "board")] HttpRequestData req)
    {
        await using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("PartyGunFunctions.board.html")
            ?? throw new InvalidOperationException("board.html が埋め込まれていません");
        using var reader = new StreamReader(stream);
        var response = req.CreateResponse(HttpStatusCode.OK);
        response.Headers.Add("Content-Type", "text/html; charset=utf-8");
        await response.WriteStringAsync(await reader.ReadToEndAsync());
        return response;
    }

    private static string? Validate(MatchResultRequest? body)
    {
        if (body is null) return "中身がありません";
        if (body.Winner is not (0 or 1)) return "winnerは0か1です";
        if (body.EndReason is not ("capture" or "timeout")) return "endReasonはcaptureかtimeoutです";
        if (body.DurationSec is < 0 or > 3600) return "durationSecが範囲外です";
        if (body.GunCount is < 0 or > 16 || body.ShieldCount is < 0 or > 16) return "人数が範囲外です";
        if (string.IsNullOrWhiteSpace(body.RoomCode) || body.RoomCode.Length > 8) return "roomCodeが不正です";
        if (body.Players is null || body.Players.Count is 0 or > 32) return "playersが不正です";
        foreach (var p in body.Players)
        {
            if (string.IsNullOrWhiteSpace(p.Name) || p.Name.Length > 32) return "名前が不正です";
            if (p.Team is not (0 or 1)) return "teamは0か1です";
            if (p.Kills < 0 || p.ShieldBreaks < 0 || p.Parries < 0 || p.Deaths < 0 ||
                p.Kills > 999 || p.ShieldBreaks > 999 || p.Parries > 999 || p.Deaths > 999) return "数が範囲外です";
        }
        return null;
    }

    private static async Task<HttpResponseData> Text(HttpRequestData req, HttpStatusCode status, string message)
    {
        var response = req.CreateResponse(status);
        response.Headers.Add("Content-Type", "text/plain; charset=utf-8");
        await response.WriteStringAsync(message);
        return response;
    }
}
