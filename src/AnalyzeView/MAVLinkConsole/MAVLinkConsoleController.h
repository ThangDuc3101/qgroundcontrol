#pragma once

#include <QtCore/QDeadlineTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringListModel>
#include <QtCore/QTimer>
#include <QtQmlIntegration/QtQmlIntegration>

class QGCPalette;
class Vehicle;

class MAVLinkConsoleController : public QStringListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("Vehicle.h")
    Q_PROPERTY(QString text READ _getText CONSTANT)
    Q_PROPERTY(bool gpsBenchAvailable READ gpsBenchAvailable NOTIFY gpsBenchChanged)
    Q_PROPERTY(bool gpsBenchPrepared READ gpsBenchPrepared NOTIFY gpsBenchChanged)
    Q_PROPERTY(bool gpsBenchBusy READ gpsBenchBusy NOTIFY gpsBenchChanged)
    Q_PROPERTY(QString gpsBenchStatus READ gpsBenchStatus NOTIFY gpsBenchChanged)

    class CommandHistory
    {
    public:
        void append(const QString &command);
        QString up(const QString &current);
        QString down(const QString &current);

    private:
        QList<QString> _history;
        int _index = 0;
        static constexpr int kMaxHistoryLength = 100;
    };

public:
    explicit MAVLinkConsoleController(QObject *parent = nullptr);
    ~MAVLinkConsoleController();

    Q_INVOKABLE void sendCommand(const QString &command);
    Q_INVOKABLE void checkGpsBenchStatus();
    Q_INVOKABLE void runGpsBenchTest();
    bool gpsBenchAvailable() const;
    bool gpsBenchPrepared() const;
    bool gpsBenchBusy() const;
    QString gpsBenchStatus() const { return _gpsBenchStatus; }
    Q_INVOKABLE QString historyUp(const QString &current) { return _history.up(current); }
    Q_INVOKABLE QString historyDown(const QString &current) { return _history.down(current); }

    /// Get clipboard data and if it has N lines, execute first N-1 commands
    ///     @param command_pre prefix to data from clipboard
    ///     @return last line of the clipboard data
    Q_INVOKABLE QString handleClipboard(const QString &command_pre);

signals:
    void gpsBenchChanged();

private slots:
    void _setActiveVehicle(Vehicle *vehicle);
    void _receiveData(uint8_t device, uint8_t flags, uint16_t timeout, uint32_t baudrate, const QByteArray &data);

private:
    enum class GpsBenchPhase { Idle, Checking, Prepared, Running };
    void _receiveGpsBenchData(const QByteArray &data);
    void _finishGpsBench(const QString &status, GpsBenchPhase phase = GpsBenchPhase::Idle);
    void _resetGpsBench();
    void _verifyGpsBenchRecovery();

    bool _processANSItext(QByteArray &line);
    void _sendSerialData(const QByteArray &data, bool close = false);
    void _writeLine(int line, const QByteArray &text);
    QString _transformLineForRichText(const QString &line) const;
    QString _getText() const;

    QGCPalette *_palette = nullptr;
    int _cursorHomePos = -1;
    int _cursorY = 0;
    int _cursorX = 0;
    QByteArray _incomingBuffer;
    QList<QMetaObject::Connection> _connections;
    CommandHistory _history;
    Vehicle *_vehicle = nullptr;
    GpsBenchPhase _gpsBenchPhase = GpsBenchPhase::Idle;
    QTimer _gpsBenchTimeout;
    QTimer _gpsBenchRefresh;
    QTimer _gpsBenchVerify;
    QElapsedTimer _gpsBenchDisarmedHeartbeat;
    QElapsedTimer _gpsBenchGroundUpdate;
    QElapsedTimer _gpsBenchPreparedAt;
    QElapsedTimer _gpsBenchLastFix;     ///< Last GPS_RAW_INT reporting a working receiver
    bool _gpsBenchOutageSeen = false;
    QByteArray _gpsBenchOutput;
    QString _gpsBenchMarker;
    QString _gpsBenchPort;
    int _gpsBenchBaud = 0;
    QString _gpsBenchStatus;

    /// The onboard shell is shared by all controllers. Closing it kills the pending "gps start",
    /// so no controller may close it until the bench cycle has finished or this deadline expires.
    static inline QDeadlineTimer _gpsBenchShellHold;
    static constexpr int kGpsBenchRunTimeoutMs = 30000;
    static constexpr int kGpsBenchVerifyDelayMs = 14000;
    static constexpr int kGpsBenchVerifyRetryMs = 4000;
    static constexpr int kGpsBenchMinOutageMs = 5000;

    static constexpr int kMaxNumLines = 500;    ///< history size (affects CPU load)
};
