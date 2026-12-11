// 遅延の計測の記録(LatencyLog)の中身。CSVのファイルを作って、1行ずつ書き足す
#include "LatencyLog.h"
#include <ctime>
#include <filesystem>
#include <process.h>
#include <share.h>

bool LatencyLog::Open()
{
    if (m_file != nullptr) return true;
    if (m_failed) return false;

    // 今の作業フォルダ(ふつうは exe のある所)の logs フォルダに、最初に書いた日時の名前で作る
    std::error_code ec;
    std::filesystem::create_directories("logs", ec);
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    // ランチャーのデモ起動では同じ秒に複数起動するので、名前の最後にプロセス番号を付けて重ならないようにする
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &local);
    char name[96];
    snprintf(name, sizeof(name), "logs/latency_%s_%lu.csv", stamp, static_cast<unsigned long>(_getpid()));

    // fopen_sは他から開けない(読むこともできない)開き方になるため、遊んでいる途中でもExcel等で読めるよう、
    // 書き込みだけ禁止して読むのは許す_fsopenで開く
    m_file = _fsopen(name, "wb", _SH_DENYWR);
    if (m_file == nullptr)
    {
        m_failed = true;
        return false;
    }
    m_path = name;
    m_start = std::chrono::steady_clock::now();

    // 先頭にUTF-8のBOM(Excelで開いた時に日本語が化けないように)と、列の名前
    fputs("\xEF\xBB\xBF", m_file);
    fputs("経過秒,フェーズ,相手,種類,往復ms,平均往復ms,ゆらぎms,ロス%,擬似遅延ms,擬似ゆらぎms,擬似ロス%\n", m_file);
    fflush(m_file);
    return true;
}

void LatencyLog::Write(const char* phase, const std::string& target, const char* kind,
    float rttMs, float avgRttMs, float jitterMs, float lossPercent,
    int pseudoDelayMs, int pseudoJitterMs, float pseudoLossPercent)
{
    if (!Open()) return;

    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count();
    // 名前にカンマが入っていると列がずれるので、全角に置き換える
    std::string safeTarget = target;
    for (size_t pos = 0; (pos = safeTarget.find(',', pos)) != std::string::npos; )
    {
        safeTarget.replace(pos, 1, "，");
        pos += 3;
    }
    fprintf(m_file, "%.1f,%s,%s,%s,%.1f,%.1f,%.1f,%.1f,%d,%d,%.1f\n",
        elapsed, phase, safeTarget.c_str(), kind, rttMs, avgRttMs, jitterMs, lossPercent,
        pseudoDelayMs, pseudoJitterMs, pseudoLossPercent);
    fflush(m_file);  // 落ちても、そこまでの記録は残るように
}

void LatencyLog::Close()
{
    if (m_file != nullptr)
    {
        fclose(m_file);
        m_file = nullptr;
    }
}
