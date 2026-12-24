#include "MAVLinkConsoleController.h"
#include "AudioOutput.h"
#include "MAVLinkProtocol.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "PX4FirmwarePlugin.h"
#include "px4_custom_mode.h"
#include "Fact.h"
#include "QGCLoggingCategory.h"
#include "QGCPalette.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QUuid>
#include <QtGui/QGuiApplication>
#include <QtGui/QClipboard>

QGC_LOGGING_CATEGORY(MAVLinkConsoleControllerLog, "AnalyzeView.MAVLinkConsoleController")

MAVLinkConsoleController::MAVLinkConsoleController(QObject *parent)
    : QStringListModel(parent)
    , _palette(new QGCPalette(this))
{
    qCDebug(MAVLinkConsoleControllerLog) << this;

    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, &MAVLinkConsoleController::_setActiveVehicle);

    _setActiveVehicle(MultiVehicleManager::instance()->activeVehicle());

    _gpsBenchTimeout.setSingleShot(true);
    connect(&_gpsBenchTimeout, &QTimer::timeout, this, [this]() {
        _setGpsBenchPhase(GpsBenchPhase::Idle, tr("No response from the GPS driver check. GPS was not turned off."));
    });
    connect(&_gpsBenchRetry, &QTimer::timeout, this, &MAVLinkConsoleController::_sendGpsBenchCommand);
    _gpsCountdown.setTimerType(Qt::PreciseTimer);
    connect(&_gpsCountdown, &QTimer::timeout, this, &MAVLinkConsoleController::_updateGpsCountdown);
    connect(&_gpsBenchRefresh, &QTimer::timeout, this, &MAVLinkConsoleController::gpsBenchChanged);
    _gpsBenchRefresh.start(1000);
}

MAVLinkConsoleController::~MAVLinkConsoleController()
{
    if (_vehicle && (gpsOff() || _gpsBenchPhase == GpsBenchPhase::TurningOn)) {
        // Last chance to restore GPS. Leave the shell open so the command can complete.
        _setGpsBenchPhase(GpsBenchPhase::TurningOn, QString());
        _sendGpsBenchCommand();
    } else if (_vehicle) {
        QByteArray msg;
        _sendSerialData(msg, true);
    }

    qCDebug(MAVLinkConsoleControllerLog) << this;
}

void MAVLinkConsoleController::sendCommand(const QString &command)
{
    QString output = command;

    // there might be multiple commands, add them separately to the history
    const QStringList lines = output.split('\n');
    for (const QString &line : lines) {
        if (!line.isEmpty()) {
            _history.append(line);
        }
    }

    (void) output.append("\n");
    _sendSerialData(qPrintable(output));
    _cursorHomePos = -1;
}

QString MAVLinkConsoleController::gpsBenchBlockReason() const
{
    const auto *manager = MultiVehicleManager::instance();
    if (!_vehicle || manager->activeVehicle() != _vehicle || manager->vehicles()->count() != 1) {
        return tr("Connect exactly one vehicle.");
    }
    if (!_vehicle->isInitialConnectComplete()) {
        return tr("Wait for the vehicle to finish connecting.");
    }
    if (!qobject_cast<PX4FirmwarePlugin *>(_vehicle->firmwarePlugin())) {
        return tr("Only PX4 is supported.");
    }
    // Releases whose GPS driver commands and status output were checked
    static const QList<int> supportedMinorVersions = {14, 15, 17};
    if (_vehicle->firmwareMajorVersion() != 1 || !supportedMinorVersions.contains(_vehicle->firmwareMinorVersion())) {
        return tr("PX4 %1.%2 is not supported, only 1.14, 1.15 and 1.17.")
            .arg(_vehicle->firmwareMajorVersion()).arg(_vehicle->firmwareMinorVersion());
    }

    const QString noConnection = tr("No live connection to the vehicle.");
    const auto *linkManager = _vehicle->vehicleLinkManager();
    if (!_gpsBenchHeartbeat.isValid() || _gpsBenchHeartbeat.elapsed() > 3000
        || !linkManager || linkManager->communicationLost() || !linkManager->communicationLostEnabled()) {
        return noConnection;
    }
    const auto link = linkManager->primaryLink().lock();
    if (!link || !link->isConnected() || link->isLogReplay() || link->linkConfiguration()->isHighLatency()) {
        return noConnection;
    }
    return QString();
}

QString MAVLinkConsoleController::gpsOffWarning() const
{
    if (!_vehicle) {
        return QString();
    }
    if (!_vehicle->armed()) {
        return tr("Vehicle is disarmed: PX4 does not enter failsafe.");
    }

    px4_custom_mode mode{};
    mode.data = _customMode;
    switch (mode.main_mode) {
    case PX4_CUSTOM_MAIN_MODE_MANUAL:
    case PX4_CUSTOM_MAIN_MODE_ALTCTL:
    case PX4_CUSTOM_MAIN_MODE_ACRO:
    case PX4_CUSTOM_MAIN_MODE_STABILIZED:
        return tr("%1 mode does not need GPS: NO failsafe will occur. Use Position, Hold or Mission mode.").arg(_vehicle->flightMode());
    default:
        break;
    }

    ParameterManager *const parameterManager = _vehicle->parameterManager();
    const QString autoDisarm = QStringLiteral("COM_DISARM_PRFLT");
    if (!_vehicle->flying() && parameterManager->parameterExists(ParameterManager::defaultComponentId, autoDisarm)) {
        const double secs = parameterManager->getParameter(ParameterManager::defaultComponentId, autoDisarm)->rawValue().toDouble();
        if (secs > 0) {
            return tr("On the ground PX4 disarms %1 s after arming (COM_DISARM_PRFLT), possibly before the failsafe.").arg(secs);
        }
    }
    return QString();
}

void MAVLinkConsoleController::turnGpsOff()
{
    if (!gpsBenchAvailable() || _gpsBenchPhase != GpsBenchPhase::Idle) {
        return;
    }

    // The port and baud rate are needed to turn GPS on again, so read them before stopping the driver
    _setGpsBenchPhase(GpsBenchPhase::Checking, tr("Checking GPS driver..."));
    _gpsBenchVehicleId = _vehicle->id();
    _gpsBenchTimeout.start(kGpsBenchCheckTimeoutMs);
    sendCommand(QStringLiteral("\ngps status\necho %1").arg(_gpsBenchMarker));
}

void MAVLinkConsoleController::turnGpsOn()
{
    if (!gpsOff()) {
        return;
    }

    _setGpsBenchPhase(GpsBenchPhase::TurningOn, tr("Turning GPS on. Waiting for confirmation..."));
    _gpsBenchRetry.start(kGpsBenchRetryMs);
    _sendGpsBenchCommand();
}

void MAVLinkConsoleController::_updateGpsCountdown()
{
    const bool wasRequested = gpsOnRequested();
    // Elapsed time instead of counted ticks: ticks are missed while the application is suspended
    _gpsAutoOnSecs = qMax(0, kGpsAutoOnSecs - qRound(_gpsOffElapsed.elapsed() / 1000.));

    if (_gpsAutoOnSecs == 0) {
        // Repeated until confirmed, so this also works if the vehicle is only reachable again later
        turnGpsOn();
        _gpsBenchStatus = tr("GPS was OFF for %1 s. Turning it on automatically, waiting for confirmation...").arg(kGpsAutoOnSecs);
    } else if (!wasRequested && gpsOnRequested()) {
        AudioOutput::instance()->say(tr("Turn GPS on now"));
    }
    emit gpsBenchChanged();
}

void MAVLinkConsoleController::_sendGpsBenchCommand()
{
    // Commands may be lost on a radio link. Both are safe to repeat: PX4 rejects "gps start" if the
    // driver is running and "gps stop" if it is not. The leading newline flushes any partial line.
    // One command per line: after a failed command, such as "gps status" of a stopped driver, NSH skips the
    // rest of a line joined with ";" and the marker would never be printed.
    if (!_vehicle) {
        return;
    }
    if (_gpsBenchPhase == GpsBenchPhase::TurningOff) {
        sendCommand(QStringLiteral("\ngps stop\ngps status\necho %1").arg(_gpsBenchMarker));
    } else if (_gpsBenchPhase == GpsBenchPhase::TurningOn) {
        sendCommand(QStringLiteral("\ngps start -d %1 -b %2 -p ubx").arg(_gpsBenchPort).arg(_gpsBenchBaud));
        sendCommand(QStringLiteral("\ngps status\necho %1").arg(_gpsBenchMarker));
    }
}

void MAVLinkConsoleController::_setGpsBenchPhase(GpsBenchPhase phase, const QString &status)
{
    _gpsBenchTimeout.stop();
    _gpsBenchRetry.stop();
    _gpsBenchPhase = phase;
    if (!gpsOff()) {
        _gpsCountdown.stop();
    }
    _gpsBenchStatus = status;
    _gpsBenchOutput.clear();
    // A new marker per phase keeps late responses from being taken for the current one
    _gpsBenchMarker = QStringLiteral("QGC_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
    emit gpsBenchChanged();
}

void MAVLinkConsoleController::_receiveGpsBenchData(const QByteArray &data)
{
    if (_gpsBenchPhase == GpsBenchPhase::Idle || _gpsBenchPhase == GpsBenchPhase::Off) {
        return;
    }

    _gpsBenchOutput += data;
    if (_gpsBenchOutput.size() > 32768) {
        _gpsBenchOutput = _gpsBenchOutput.right(4096);
    }

    QString output = QString::fromUtf8(_gpsBenchOutput);
    static const QRegularExpression ansi(QStringLiteral("\\x1b\\[[0-?]*[ -/]*[@-~]"));
    output.remove(ansi);
    output.remove(QLatin1Char('\r'));
    const QRegularExpression marker(QStringLiteral("(?:^|\\n)%1(?:\\n|$)")
                                        .arg(QRegularExpression::escape(_gpsBenchMarker)));
    if (!marker.match(output).hasMatch()) {
        return;
    }
    _gpsBenchOutput.clear();

    static const QRegularExpression statusPattern(QStringLiteral(
        "status:\\s*(OK|NOT OK)\\s*,\\s*port:\\s*(/dev/ttyS[0-9]+)\\s*,\\s*baudrate:\\s*([0-9]+)"));
    const auto status = statusPattern.match(output);
    const bool healthyUbx = status.hasMatch() && status.captured(1) == QStringLiteral("OK")
        && output.contains(QStringLiteral("Main GPS"))
        && output.contains(QStringLiteral("protocol: UBX"))
        && !output.contains(QStringLiteral("Secondary GPS"));

    switch (_gpsBenchPhase) {
    case GpsBenchPhase::Checking: {
        const int baud = healthyUbx ? status.captured(3).toInt() : 0;
        if (!gpsBenchAvailable() || baud <= 0 || baud > 3000000) {
            _setGpsBenchPhase(GpsBenchPhase::Idle, tr("A healthy single UBX serial GPS could not be verified. GPS was not turned off."));
            return;
        }
        _gpsBenchPort = status.captured(2);
        _gpsBenchBaud = baud;
        _gpsOffSawNormal = false;
        _gpsOffFailsafeSeen = false;
        _gpsOffElapsed.start();
        _gpsAutoOnSecs = kGpsAutoOnSecs;
        _gpsCountdown.start(1000);
        _setGpsBenchPhase(GpsBenchPhase::TurningOff, tr("Turning GPS off. Waiting for confirmation..."));
        _gpsBenchRetry.start(kGpsBenchRetryMs);
        _sendGpsBenchCommand();
        break;
    }
    case GpsBenchPhase::TurningOff:
        // Otherwise keep repeating the command: the response may have been damaged by packet loss
        if (output.contains(QStringLiteral("not running")) && !output.contains(QStringLiteral("Main GPS"))) {
            _setGpsBenchPhase(GpsBenchPhase::Off, _gpsOffFailsafeSeen ? _gpsBenchStatus : tr("GPS is OFF. Waiting for failsafe."));
        }
        break;
    case GpsBenchPhase::TurningOn:
        if (healthyUbx && status.captured(2) == _gpsBenchPort) {
            _setGpsBenchPhase(GpsBenchPhase::Idle, tr("GPS is ON. Wait for a 3D fix before using Position mode."));
        }
        break;
    default:
        break;
    }
}

void MAVLinkConsoleController::_receiveGpsBenchHeartbeat(const mavlink_message_t &message)
{
    mavlink_heartbeat_t heartbeat;
    mavlink_msg_heartbeat_decode(&message, &heartbeat);
    _gpsBenchHeartbeat.start();
    _customMode = heartbeat.custom_mode;

    if (gpsOff() && !_gpsOffFailsafeSeen) {
        const qint64 secs = _gpsOffElapsed.elapsed() / 1000;
        if ((heartbeat.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) == 0) {
            if (_gpsOffSawNormal) {
                _gpsOffSawNormal = false;
                _gpsBenchStatus = tr("Vehicle DISARMED after %1 s, before any failsafe. GPS is still OFF.").arg(secs);
            }
        } else if (heartbeat.system_status != MAV_STATE_CRITICAL) {
            _gpsOffSawNormal = true;
            if (_gpsBenchPhase == GpsBenchPhase::Off) {
                const QString warning = gpsOffWarning();
                _gpsBenchStatus = tr("GPS is OFF for %1 s, no failsafe yet.").arg(secs)
                                  + (warning.isEmpty() ? QString() : QLatin1Char(' ') + warning);
            }
        } else if (_gpsOffSawNormal) {
            _gpsOffFailsafeSeen = true;
            _gpsBenchStatus = tr("GPS is OFF. FAILSAFE reported after %1 s.").arg(secs);
        }
    }
    emit gpsBenchChanged();
}

QString MAVLinkConsoleController::handleClipboard(const QString &command_pre)
{
    QString clipboardData = command_pre + QGuiApplication::clipboard()->text();

    const int lastLinePos = clipboardData.lastIndexOf('\n');
    if (lastLinePos != -1) {
        const QString commands = clipboardData.mid(0, lastLinePos);
        sendCommand(commands);
        clipboardData = clipboardData.mid(lastLinePos + 1);
    }

    return clipboardData;
}

void MAVLinkConsoleController::_setActiveVehicle(Vehicle *vehicle)
{
    for (QMetaObject::Connection &con : _connections) {
        (void) disconnect(con);
    }
    _connections.clear();

    _vehicle = vehicle;
    _gpsBenchHeartbeat.invalidate();
    const bool gpsNeedsRestore = gpsOff() || _gpsBenchPhase == GpsBenchPhase::TurningOn;
    if (gpsNeedsRestore && (!_vehicle || _vehicle->id() == _gpsBenchVehicleId)) {
        // Keep the state so GPS can still be turned on after a reconnect
        if (!_vehicle) {
            _gpsBenchStatus = tr("Vehicle disconnected while GPS is off. Reconnect: GPS is then turned on.");
        } else if (gpsOff()) {
            _gpsBenchStatus = tr("Vehicle reconnected. GPS was turned OFF, turn it on again.");
        } else {
            _gpsBenchStatus = tr("Turning GPS on. Waiting for confirmation...");
        }
        emit gpsBenchChanged();
    } else {
        _setGpsBenchPhase(GpsBenchPhase::Idle, QString());
    }
    if (_vehicle) {
        _incomingBuffer.clear();
        // Reset the model
        setStringList(QStringList());
        _cursorY = 0;
        _cursorX = 0;
        _cursorHomePos = -1;
        _connections << connect(_vehicle, &Vehicle::mavlinkSerialControl, this, &MAVLinkConsoleController::_receiveData);
        _connections << connect(_vehicle, &Vehicle::mavlinkMessageReceived, this, [this](const mavlink_message_t &message) {
            if (!_vehicle || message.compid != _vehicle->defaultComponentId()) {
                return;
            }
            if (message.msgid == MAVLINK_MSG_ID_HEARTBEAT) {
                _receiveGpsBenchHeartbeat(message);
            }
        });
    }
}

void MAVLinkConsoleController::_receiveData(uint8_t device, uint8_t flags, uint16_t timeout, uint32_t baudrate, const QByteArray &data)
{
    Q_UNUSED(flags); Q_UNUSED(timeout); Q_UNUSED(baudrate);

    if (device != SERIAL_CONTROL_DEV_SHELL) {
        return;
    }

    _receiveGpsBenchData(data);

    // Append incoming data and parse for ANSI codes
    (void) _incomingBuffer.append(data);

    while (!_incomingBuffer.isEmpty()) {
        bool newline = false;

        int idx = _incomingBuffer.indexOf('\n');
        if (idx == -1) {
            // Read the whole incoming buffer
            idx = _incomingBuffer.size();
        } else {
            newline = true;
        }

        QByteArray fragment = _incomingBuffer.mid(0, idx);
        if (!_processANSItext(fragment)) {
            // ANSI processing failed, need more data
            return;
        }

        _writeLine(_cursorY, fragment);
        if (newline) {
            _cursorY++;
            _cursorX = 0;
            // ensure line exists
            const int rc = rowCount();
            if (_cursorY >= rc) {
                (void) insertRows(rc, 1 + _cursorY - rc);
            }
        }

        (void) _incomingBuffer.remove(0, idx + (newline ? 1 : 0));
    }
}

void MAVLinkConsoleController::_sendSerialData(const QByteArray &data, bool close)
{
    if (!_vehicle) {
        qCWarning(MAVLinkConsoleControllerLog) << "_sendSerialData called with no active vehicle";
        return;
    }

    SharedLinkInterfacePtr sharedLink = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!sharedLink) {
        return;
    }

    // Send maximum sized chunks until the complete buffer is transmitted
    QByteArray output(data);
    while (output.size()) {
        QByteArray chunk(output.left(MAVLINK_MSG_SERIAL_CONTROL_FIELD_DATA_LEN));
        const int dataSize = chunk.size();

        // Ensure the buffer is large enough, as the MAVLink parser expects MAVLINK_MSG_SERIAL_CONTROL_FIELD_DATA_LEN bytes
        (void) chunk.append(MAVLINK_MSG_SERIAL_CONTROL_FIELD_DATA_LEN - chunk.size(), '\0');

        const uint8_t flags = close ? 0 : SERIAL_CONTROL_FLAG_EXCLUSIVE |  SERIAL_CONTROL_FLAG_RESPOND | SERIAL_CONTROL_FLAG_MULTI;

        mavlink_message_t msg;
        (void) mavlink_msg_serial_control_pack_chan(
            MAVLinkProtocol::instance()->getSystemId(),
            MAVLinkProtocol::getComponentId(),
            sharedLink->mavlinkChannel(),
            &msg,
            SERIAL_CONTROL_DEV_SHELL,
            flags,
            0,
            0,
            dataSize,
            reinterpret_cast<uint8_t*>(chunk.data()),
            _vehicle->id(),
            _vehicle->defaultComponentId()
        );

        (void) _vehicle->sendMessageOnLinkThreadSafe(sharedLink.get(), msg);
        (void) output.remove(0, chunk.size());
    }
}

bool MAVLinkConsoleController::_processANSItext(QByteArray &line)
{
    // Iterate over the incoming buffer to parse off known ANSI control codes
    for (int i = 0; i < line.size(); i++) {
        if (line[i] != '\x1B') {
            continue;
        }

        // For ANSI codes we expect at least 3 incoming chars
        if ((i >= (line.size() - 2)) || (line[i + 1] != '[')) {
            // We can reasonably expect a control code was fragemented
            // Stop parsing here and wait for it to come in
            return false;
        }

        switch (line[i + 2]) {
        case 'H':
            if (_cursorHomePos == -1) {
                // Assign new home position if home is unset
                _cursorHomePos = _cursorY;
            } else {
                // Rewind write cursor position to home
                _cursorY = _cursorHomePos;
                _cursorX = 0;
            }
            break;
        case 'K':
            // Erase the current line to the end
            if (_cursorY < rowCount()) {
                const QModelIndex idx = index(_cursorY);
                QString updated = data(idx, Qt::DisplayRole).toString();
                const int eraseIdx = _cursorX + i;
                if (eraseIdx < updated.length()) {
                    (void) setData(idx, updated.remove(eraseIdx, updated.length()));
                }
            }
            break;
        case '2':
            // Check for sufficient buffer size
            if (i >= (line.size() - 3)) {
                return false;
            }

            if ((line[i + 3] == 'J') && (_cursorHomePos != -1)) {
                // Erase everything and rewind to home
                const bool blocked = blockSignals(true);
                for (int j = _cursorHomePos; j < rowCount(); j++) {
                    (void) setData(index(j), "");
                }
                (void) blockSignals(blocked);

                const QVector<int> roles({Qt::DisplayRole, Qt::EditRole});
                emit dataChanged(index(_cursorY), index(rowCount()), roles);
            }

            // Even if we didn't understand this ANSI code, remove the 4th char
            (void) line.remove(i + 3,1);
            break;
        default:
            continue;
        }

        // Remove the parsed ANSI code and decrement the bufferpos
        (void) line.remove(i, 3);
        i--;
    }

    return true;
}

QString MAVLinkConsoleController::_transformLineForRichText(const QString &line) const
{
    QString ret = line.toHtmlEscaped().replace(" ","&nbsp;").replace("\t", "&nbsp;&nbsp;&nbsp;&nbsp;");

    if (ret.startsWith("WARN", Qt::CaseSensitive)) {
        (void) ret.replace(0, 4, "<font color=\"" + _palette->colorOrange().name() + "\">WARN</font>");
    } else if (ret.startsWith("ERROR", Qt::CaseSensitive)) {
        (void) ret.replace(0, 5, "<font color=\"" + _palette->colorRed().name() + "\">ERROR</font>");
    }

    return ret;
}

QString MAVLinkConsoleController::_getText() const
{
    QString ret;
    if (rowCount() > 0) {
        ret = _transformLineForRichText(data(index(0), Qt::DisplayRole).toString());
    }

    for (int i = 1; i < rowCount(); ++i) {
        ret += ("<br>" + _transformLineForRichText(data(index(i), Qt::DisplayRole).toString()));
    }

    return ret;
}

void MAVLinkConsoleController::_writeLine(int line, const QByteArray &text)
{
    const int rc = rowCount();
    if (line >= rc) {
        (void) insertRows(rc, 1 + line - rc);
    }

    if (rowCount() > kMaxNumLines) {
        const int count = rowCount() - kMaxNumLines;
        (void) removeRows(0, count);
        line -= count;
        _cursorY -= count;
        _cursorHomePos -= count;
        if (_cursorHomePos < 0) {
            _cursorHomePos = -1;
        }
    }

    const QModelIndex idx = index(line);
    QString updated = data(idx, Qt::DisplayRole).toString();
    (void) updated.replace(_cursorX, text.size(), text);
    (void) setData(idx, updated);
    _cursorX += text.size();
}

void MAVLinkConsoleController::CommandHistory::append(const QString &command)
{
    if (!command.isEmpty()) {
        // do not append duplicates
        if ((_history.isEmpty()) || (_history.last() != command)) {
            if (_history.length() >= CommandHistory::kMaxHistoryLength) {
                _history.removeFirst();
            }
            _history.append(command);
        }
    }

    _index = _history.length();
}

QString MAVLinkConsoleController::CommandHistory::up(const QString &current)
{
    if (_index <= 0) {
        return current;
    }

    --_index;
    if (_index < _history.length()) {
        return _history[_index];
    }

    return QStringLiteral("");
}

QString MAVLinkConsoleController::CommandHistory::down(const QString &current)
{
    if (_index >= _history.length()) {
        return current;
    }

    ++_index;
    if (_index < _history.length()) {
        return _history[_index];
    }

    return QStringLiteral("");
}
