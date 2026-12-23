#include "ResourceMonitor.h"

#include <QFile>
#include <QGuiApplication>
#include <QLibrary>
#include <QQuickWindow>
#include <QTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <d3d11.h>
#elif defined(Q_OS_LINUX) && QT_CONFIG(opengl)
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#endif

namespace qm {
namespace {

bool graphicsAvailable = false;

bool probeGraphics()
{
#ifdef Q_OS_WIN
    // Request a physical driver explicitly. A software WARP device can also
    // create a D3D context, but is expensive on machines with limited CPU.
    QLibrary library(QStringLiteral("d3d11"));
    auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(library.resolve("D3D11CreateDevice"));
    if (!create)
        return false;
    ID3D11Device *device = nullptr;
    D3D_FEATURE_LEVEL level{};
    const auto result = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                               &device, &level, nullptr);
    if (device)
        device->Release();
    return SUCCEEDED(result) && level >= D3D_FEATURE_LEVEL_10_0;
#elif defined(Q_OS_LINUX) && QT_CONFIG(opengl)
    QOpenGLContext context;
    if (!context.create())
        return false;
    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface))
        return false;
    const auto *name = context.functions()->glGetString(GL_RENDERER);
    const auto driver = QByteArray(reinterpret_cast<const char *>(name)).toLower();
    context.doneCurrent();
    return !driver.isEmpty() && !driver.contains("llvmpipe") && !driver.contains("softpipe")
           && !driver.contains("software rasterizer");
#else
    return true;
#endif
}

} // namespace

void ResourceMonitor::configureGraphics()
{
    // Respect explicit Qt backend selections and headless test environments.
    if (!qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")
        || !qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND"))
        return;
    graphicsAvailable = probeGraphics();
    if (!graphicsAvailable)
        QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
#ifdef Q_OS_WIN
    else
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    qInfo() << "Qt Quick renderer" << rendererName();
}

QString ResourceMonitor::rendererName()
{
    // graphicsApi() alone can still return the platform default when the
    // software scene graph or a runtime fallback actually draws the window.
    auto api = QQuickWindow::graphicsApi();
    if (QQuickWindow::sceneGraphBackend() == QLatin1String("software")
        || qEnvironmentVariable("QT_QUICK_BACKEND") == QLatin1String("software"))
        api = QSGRendererInterface::Software;
    for (auto *window : QGuiApplication::allWindows()) {
        auto *quick = qobject_cast<QQuickWindow *>(window);
        if (quick && quick->isSceneGraphInitialized() && quick->rendererInterface()) {
            api = quick->rendererInterface()->graphicsApi();
            break;
        }
    }
    switch (api) {
    case QSGRendererInterface::Direct3D11: return QStringLiteral("Direct3D 11");
    case QSGRendererInterface::Direct3D12: return QStringLiteral("Direct3D 12");
    case QSGRendererInterface::OpenGL: return QStringLiteral("OpenGL");
    case QSGRendererInterface::Vulkan: return QStringLiteral("Vulkan");
    case QSGRendererInterface::Metal: return QStringLiteral("Metal");
    case QSGRendererInterface::Software: return QStringLiteral("CPU");
    default: return QStringLiteral("Qt Quick");
    }
}

ResourceMonitor::ResourceMonitor(QObject *parent)
    : QObject(parent), m_timer(new QTimer(this)), m_gpuAvailable(graphicsAvailable)
{
    connect(m_timer, &QTimer::timeout, this, &ResourceMonitor::sample);
}

ResourceMonitor::~ResourceMonitor() = default;

void ResourceMonitor::start(int intervalMs)
{
    m_prevIdle = m_prevTotal = 0;
    sample();
    m_timer->start(qMax(100, intervalMs));
}

void ResourceMonitor::stop() { m_timer->stop(); }
double ResourceMonitor::cpuLoad() const { return m_cpuLoad; }
bool ResourceMonitor::gpuAvailable() const { return m_gpuAvailable; }
ResourceMonitor::Pressure ResourceMonitor::pressure() const { return m_pressure; }

void ResourceMonitor::sample()
{
    m_cpuLoad = readCpuLoad();
    const bool lowRam = m_availableMiB >= 0 && m_availableMiB < 384;
    const auto next = lowRam || m_cpuLoad >= 0.90 ? Pressure::High
                    : m_cpuLoad >= 0.72 ? Pressure::Medium : Pressure::Low;
    if (m_pressure != next) {
        m_pressure = next;
        Q_EMIT pressureChanged(next);
    }
    Q_EMIT loadChanged();
}

double ResourceMonitor::readCpuLoad()
{
    quint64 idle = 0, total = 0;
    m_availableMiB = -1;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        m_availableMiB = int(memory.ullAvailPhys >> 20);
    FILETIME i{}, k{}, u{};
    if (!GetSystemTimes(&i, &k, &u))
        return -1;
    const auto ticks = [](FILETIME time) {
        return (quint64(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    idle = ticks(i);
    total = ticks(k) + ticks(u); // Kernel time includes idle.
#elif defined(Q_OS_LINUX)
    QFile memory(QStringLiteral("/proc/meminfo"));
    if (memory.open(QIODevice::ReadOnly)) {
        for (const auto &line : memory.readAll().split('\n')) {
            if (line.startsWith("MemAvailable:"))
                m_availableMiB = int(line.simplified().split(' ').value(1).toLongLong() / 1024);
        }
    }
    QFile stats(QStringLiteral("/proc/stat"));
    if (!stats.open(QIODevice::ReadOnly))
        return -1;
    const auto fields = stats.readLine().simplified().split(' ');
    if (fields.size() < 5 || fields[0] != "cpu")
        return -1;
    for (int n = 1; n <= 8; ++n)
        total += fields.value(n).toULongLong();
    idle = fields[4].toULongLong() + fields.value(5).toULongLong();
#else
    return -1;
#endif
    const double load = m_prevTotal && total > m_prevTotal && idle >= m_prevIdle
        ? qBound(0.0, 1.0 - double(idle - m_prevIdle) / double(total - m_prevTotal), 1.0) : -1.0;
    m_prevIdle = idle;
    m_prevTotal = total;
    return load;
}

} // namespace qm
