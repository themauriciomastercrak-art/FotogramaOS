#include "winshell.h"
#include <QFile>
#include <QProcess>
#include <QWidget>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <mmsystem.h>
namespace winshell {
void setAppId() {
    // shell32 en tiempo de ejecución: la función no está en todas las bibliotecas de importación.
    using Fn = HRESULT(WINAPI*)(PCWSTR);
    if (auto* m = LoadLibraryW(L"shell32.dll"))
        if (auto f = reinterpret_cast<Fn>(
                reinterpret_cast<void*>(GetProcAddress(m, "SetCurrentProcessExplicitAppUserModelID"))))
            f(L"Fotograma.Editor");
}
QString download(const QString& url, const QString& file, const std::atomic<bool>& cancel,
                 const std::function<void(qint64)>& progress) {
    struct H {
        HINTERNET h = nullptr;
        ~H() {
            if (h) WinHttpCloseHandle(h);
        }
    } s, c, r;  // se cierran en orden inverso
    const auto fail = [](const char* w) {
        const DWORD e = GetLastError();
        if (e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_CANNOT_CONNECT)
            return QString::fromUtf8("No hay conexión a internet, o un cortafuegos bloquea la descarga");
        return QString::fromUtf8(w) + QString(" (error %1)").arg(e);
    };
    const std::wstring u = url.toStdWString();
    wchar_t host[256] = {}, path[2048] = {};
    URL_COMPONENTS p{};
    p.dwStructSize = sizeof p;
    p.lpszHostName = host;
    p.dwHostNameLength = 256;
    p.lpszUrlPath = path;
    p.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &p)) return fail("Dirección no válida");
    const QString px = qEnvironmentVariable("FG_PROXY");  // solo para las pruebas automáticas
    s.h = WinHttpOpen(L"Fotograma", px.isEmpty() ? 4 /* proxy automático de Windows */ : WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                      px.isEmpty() ? nullptr : px.toStdWString().c_str(), nullptr, 0);
    if (!s.h) return fail("Windows no permite descargar");
    WinHttpSetTimeouts(s.h, 15000, 15000, 30000, 30000);
    c.h = WinHttpConnect(s.h, host, p.nPort, 0);
    if (!c.h) return fail("No se pudo conectar");
    r.h = WinHttpOpenRequest(c.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             WINHTTP_FLAG_SECURE);
    if (!r.h || !WinHttpSendRequest(r.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(r.h, nullptr))
        return fail("No se pudo conectar");
    DWORD code = 0, n = sizeof code;
    WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
    if (code != 200) return QString::fromUtf8("El servidor respondió %1. Prueba más tarde").arg(code);
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return QString::fromUtf8("No se pudo escribir en el disco");
    std::vector<char> b(1 << 17);
    qint64 got = 0;
    while (!cancel) {
        if (!WinHttpReadData(r.h, b.data(), DWORD(b.size()), &n)) return fail("Se cortó la descarga");
        if (!n) return {};
        if (f.write(b.data(), n) != qint64(n)) return QString::fromUtf8("No queda espacio en el disco");
        progress(got += n);
    }
    return {};
}
void playSound(const QString& f) {
    PlaySoundW(f.toStdWString().c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}
void darkTitleBar(QWidget* w) {
    const HWND h = reinterpret_cast<HWND>(w->winId());
    BOOL on = TRUE;
    DwmSetWindowAttribute(h, 20, &on, sizeof on);  // DWMWA_USE_IMMERSIVE_DARK_MODE
    COLORREF c = RGB(0x12, 0x13, 0x17);
    DwmSetWindowAttribute(h, 35, &c, sizeof c);  // DWMWA_CAPTION_COLOR (Windows 11; en el 10 se ignora)
}
void taskbarProgress(QWidget* w, double f) {
    static ITaskbarList3* t = [] {
        ITaskbarList3* p = nullptr;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(CoCreateInstance(__uuidof(TaskbarList), nullptr, CLSCTX_ALL, __uuidof(ITaskbarList3),
                                    reinterpret_cast<void**>(&p))))
            return static_cast<ITaskbarList3*>(nullptr);
        p->HrInit();
        return p;
    }();
    static int last = -2;
    const int now = f < 0 ? -1 : int(f * 1000);
    if (!t || now == last) return;
    last = now;
    const HWND h = reinterpret_cast<HWND>(w->winId());
    t->SetProgressState(h, f < 0 ? TBPF_NOPROGRESS : TBPF_NORMAL);
    if (f >= 0) t->SetProgressValue(h, ULONGLONG(now), 1000);
}
}  // namespace winshell
#else
namespace winshell {
void setAppId() {}
void playSound(const QString&) {}
QString download(const QString& url, const QString& file, const std::atomic<bool>& cancel,
                 const std::function<void(qint64)>& progress) {
    QProcess p;
    p.start("curl", {"-sfL", "-o", file, url});
    while (!p.waitForFinished(200)) {
        if (p.state() == QProcess::NotRunning) break;
        if (cancel) p.kill();
        progress(QFile(file).size());
    }
    return p.exitCode() ? QString("curl %1").arg(p.exitCode()) : QString();
}
void darkTitleBar(QWidget*) {}
void taskbarProgress(QWidget*, double) {}
}  // namespace winshell
#endif
