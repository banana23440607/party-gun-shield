// 試合結果を受け取って残し、戦績を返すAzure Functions(今はサーバーから結果を送っていない。試合の記録はVMのMySQLに残す)
using Microsoft.Extensions.Hosting;

var host = new HostBuilder()
    .ConfigureFunctionsWorkerDefaults()
    .Build();

host.Run();
