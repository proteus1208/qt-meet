#pragma once

#include <QQuickWindow>
#include <QtTest>
#ifdef Q_OS_WIN
#  include <qt_windows.h>
#endif

inline void checkDesktopFrame(QQuickWindow *window)
{
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() != "windows") return;
    QVERIFY(QTest::qWaitForWindowExposed(window));
    const HWND handle = reinterpret_cast<HWND>(window->winId());
    const auto style = GetWindowLongPtrW(handle,GWL_STYLE);
    QVERIFY((style & WS_OVERLAPPEDWINDOW) == WS_OVERLAPPEDWINDOW);
    auto hit = [&](int x,int y) {
        POINT p{qRound(x*window->devicePixelRatio()),qRound(y*window->devicePixelRatio())};
        ClientToScreen(handle,&p);
        return int(SendMessageW(handle,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y)));
    };
    QCOMPARE(hit(2,2),HTTOPLEFT);
    QCOMPARE(hit(window->width()/2,20),HTCAPTION);
    QCOMPARE(hit(window->width()-69,20),HTMAXBUTTON);
    QCOMPARE(hit(window->width()-23,20),HTCLIENT);
    QCOMPARE(hit(window->width()-115,20),HTCLIENT);
    QCOMPARE(hit(150,120),HTCLIENT);
    RECT frame{},client{};
    GetWindowRect(handle,&frame);
    GetClientRect(handle,&client);
    QCOMPARE(frame.right-frame.left,client.right);
    QCOMPARE(frame.bottom-frame.top,client.bottom);
    const auto normal=window->geometry();
    auto *header=window->findChild<QObject *>("desktopHeader");
    auto *layouts=window->findChild<QObject *>("windowLayouts");
    QVERIFY(header && layouts);
    if (window->isActive() && window->screen()->availableGeometry().width()>=window->minimumWidth()*2) {
        QVERIFY(QMetaObject::invokeMethod(header,"showLayouts"));
        QTRY_VERIFY(layouts->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(layouts,"close"));
    }
    SendMessageW(handle,WM_NCLBUTTONDOWN,HTMAXBUTTON,0);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(client.right-qRound(69*window->devicePixelRatio()),qRound(20*window->devicePixelRatio())));
    QTRY_COMPARE(window->visibility(),QWindow::Maximized);
    QCOMPARE(hit(window->width()-69,20),HTMAXBUTTON);
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    QVERIFY(GetMonitorInfoW(MonitorFromWindow(handle,MONITOR_DEFAULTTONEAREST),&info));
    GetClientRect(handle,&client);
    QCOMPARE(client.right,info.rcWork.right-info.rcWork.left);
    QCOMPARE(client.bottom,info.rcWork.bottom-info.rcWork.top);
    SendMessageW(handle,WM_SYSCOMMAND,SC_RESTORE,0);
    QTRY_COMPARE(window->visibility(),QWindow::Windowed);
    QTRY_COMPARE(window->size(),normal.size());
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(),QWindow::FullScreen);
    QTest::qWait(120);
    window->showNormal();
    QTRY_COMPARE(window->visibility(),QWindow::Windowed);
    QTest::qWait(120);
    QCOMPARE(window->size(),normal.size());
    QCOMPARE(hit(window->width()-69,20),HTMAXBUTTON);
#else
    Q_UNUSED(window)
#endif
}
