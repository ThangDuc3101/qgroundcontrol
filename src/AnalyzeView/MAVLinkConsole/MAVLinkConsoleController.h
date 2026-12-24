#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringListModel>
#include <QtCore/QTimer>
#include <QtQmlIntegration/QtQmlIntegration>

#include "QGCMAVLink.h"

class QGCPalette;
class Vehicle;

class MAVLinkConsoleController : public QStringListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("Vehicle.h")
    Q_PROPERTY(QString text READ _getText CONSTANT)
    Q_PROPERTY(bool gpsBenchAvailable READ gpsBenchAvailable NOTIFY gpsBenchChanged)
    Q_PROPERTY(bool gpsBenchBusy READ gpsBenchBusy NOTIFY gpsBenchChanged)
    Q_PROPERTY(bool gpsOff READ gpsOff NOTIFY gpsBenchChanged)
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
    /// Verifies the GPS driver and then stops it. GPS stays off until turnGpsOn() is called.
    Q_INVOKABLE void turnGpsOff();
    /// Restarts the GPS driver, repeating the command until the vehicle confirms it
    Q_INVOKABLE void turnGpsOn();
    /// @return Why no failsafe is to be expected in the current vehicle state, empty if one is
    Q_INVOKABLE QString gpsOffWarning() const;
    bool gpsBenchAvailable() const;
    /// @return true: waiting for the vehicle, the GPS can't be switched right now
    bool gpsBenchBusy() const { return _gpsBenchPhase == GpsBenchPhase::Checking || _gpsBenchPhase == GpsBenchPhase::TurningOn; }
    /// @return true: GPS was commanded off and can be turned on again
    bool gpsOff() const { return _gpsBenchPhase == GpsBenchPhase::TurningOff || _gpsBenchPhase == GpsBenchPhase::Off; }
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
    enum class GpsBenchPhase { Idle, Checking, TurningOff, Off, TurningOn };
    void _receiveGpsBenchData(const QByteArray &data);
    void _receiveGpsBenchHeartbeat(const mavlink_message_t &message);
    void _setGpsBenchPhase(GpsBenchPhase phase, const QString &status);
    void _sendGpsBenchCommand();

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
    QTimer _gpsBenchRetry;
    QElapsedTimer _gpsBenchHeartbeat;
    QElapsedTimer _gpsOffElapsed;
    bool _gpsOffSawNormal = false;      ///< Vehicle was armed without failsafe since GPS was turned off
    bool _gpsOffFailsafeSeen = false;
    uint32_t _customMode = 0;
    QByteArray _gpsBenchOutput;
    QString _gpsBenchMarker;
    QString _gpsBenchPort;
    int _gpsBenchBaud = 0;
    int _gpsBenchVehicleId = 0;         ///< Vehicle whose GPS was turned off, kept while it is disconnected
    QString _gpsBenchStatus;

    static constexpr int kGpsBenchCheckTimeoutMs = 12000;
    static constexpr int kGpsBenchRetryMs = 4000;

    static constexpr int kMaxNumLines = 500;    ///< history size (affects CPU load)
};
