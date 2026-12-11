// DBに表を作る・権限を渡すためのSQLファイルを流す道具
// 使い方: dotnet run -- <SQLファイル> [<SQLファイル> ...]
// サインインは「az login」した人の身元をそのまま使う(パスワードはどこにも書かない)
using Microsoft.Data.SqlClient;

// 接続先(partygun-db)。Active Directory Default は az login の身元などを順に試してくれる
const string connectionString =
    "Server=tcp:partygun-sql-rh1106.database.windows.net,1433;Database=partygun-db;" +
    "Authentication=Active Directory Default;Encrypt=True;Connect Timeout=120;";

if (args.Length == 0)
{
    Console.Error.WriteLine("SQLファイルを指定してください");
    return 1;
}

// 無料枠のDBは使っていない間は眠っていて、起きるまで1分ほどかかることがあるので待ち時間を長めにしている
await using var connection = new SqlConnection(connectionString);
await connection.OpenAsync();
Console.WriteLine($"接続しました: {connection.DataSource} / {connection.Database}");

foreach (var path in args)
{
    var sql = await File.ReadAllTextAsync(path);
    await using var command = new SqlCommand(sql, connection) { CommandTimeout = 120 };
    await command.ExecuteNonQueryAsync();
    Console.WriteLine($"流しました: {Path.GetFileName(path)}");
}

// 確かめ: 今ある表と、Functionsの身元に渡した役割
await using (var check = new SqlCommand(
    "SELECT name FROM sys.tables ORDER BY name;" +
    "SELECT r.name AS role_name, m.name AS member_name FROM sys.database_role_members rm " +
    "JOIN sys.database_principals r ON r.principal_id = rm.role_principal_id " +
    "JOIN sys.database_principals m ON m.principal_id = rm.member_principal_id WHERE m.name <> 'dbo';", connection))
await using (var reader = await check.ExecuteReaderAsync())
{
    while (await reader.ReadAsync()) Console.WriteLine($"表: {reader.GetString(0)}");
    await reader.NextResultAsync();
    while (await reader.ReadAsync()) Console.WriteLine($"役割: {reader.GetString(1)} → {reader.GetString(0)}");
}
return 0;
