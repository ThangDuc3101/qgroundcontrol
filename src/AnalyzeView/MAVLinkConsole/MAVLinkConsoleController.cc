#include "MAVLinkConsoleController.h"
#include "MAVLinkProtocol.h"
#include "MultiVehicleManager.h"
#include "PX4FirmwarePlugin.h"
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
        _finishGpsBench(tr("No confirmed response. Verify GPS status before proceeding."));
    });
    connect(&_gpsBenchVerify, &QTimer::timeout, this, &MAVLinkConsoleController::_verifyGpsBenchRecovery);
    connect(&_gpsBenchRefresh, &QTimer::timeout, this, &MAVLinkConsoleController::gpsBenchChanged);
    _gpsBenchRefresh.start(1000);
}

MAVLinkConsoleController::~MAVLinkConsoleController()
{
    if (_vehicle && _gpsBenchShellHold.hasExpired()) {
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

bool MAVLinkConsoleController::gpsBenchAvailable() const
{
    const auto *manager = MultiVehicleManager::instance();
    if (!_vehicle || manager->activeVehicle() != _vehicle || manager->vehicles()->count() != 1
        || !_vehicle->isInitialConnectComplete() || _vehicle->armed() || _vehicle->flying()
        || !qobject_cast<PX4FirmwarePlugin *>(_vehicle->firmwarePlugin())
        || _vehicle->firmwareMajorVersion() != 1
        || (_vehicle->firmwareMinorVersion() != 14 && _vehicle->firmwareMinorVersion() != 15)
        || !_gpsBenchDisarmedHeartbeat.isValid() || _gpsBenchDisarmedHeartbeat.elapsed() > 3000
        || !_gpsBenchGroundUpdate.isValid() || _gpsBenchGroundUpdate.elapsed() > 5000) {
        return false;
    }

    const auto *linkManager = _vehicle->vehicleLinkManager();
    if (!linkManager || linkManager->communicationLost() || !linkManager->communicationLostEnabled()) {
        return false;
    }

    const auto link = linkManager->primaryLink().lock();
    return link && link->isConnected() && !link->isLogReplay() && !link->linkConfiguration()->isHighLatency();
}

bool MAVLinkConsoleController::gpsBenchPrepared() const
{
    return _gpsBenchPhase == GpsBenchPhase::Prepared && gpsBenchAvailable()
           && _gpsBenchPreparedAt.isValid() && _gpsBenchPreparedAt.elapsed() < 30000;
}

bool MAVLinkConsoleController::gpsBenchBusy() const
{
    return _gpsBenchPhase == GpsBenchPhase::Checking || _gpsBenchPhase == GpsBenchPhase::Running;
}

void MAVLinkConsoleController::checkGpsBenchStatus()
{
    if (!gpsBenchAvailable() || gpsBenchBusy()) {
        return;
    }

    _resetGpsBench();
    _gpsBenchPhase = GpsBenchPhase::Checking;
    _gpsBenchStatus = tr("Checking GPS driver and shell...");
    _gpsBenchMarker = QStringLiteral("QGC_CHECK_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
    _gpsBenchTimeout.start(12000);
    emit gpsBenchChanged();
    sendCommand(QStringLiteral("gps status\nsleep 1; echo %1").arg(_gpsBenchMarker));
}

void MAVLinkConsoleController::runGpsBenchTest()
{
    if (!gpsBenchPrepared()) {
        return;
    }

    // Stop and restart must share one MAVLink packet: on a lossy radio link, a separately sent
    // restart could be lost and leave the GPS stopped. The leading newline flushes any partial line.
    const QString command = QStringLiteral("\ngps stop; sleep 10; gps start -d %1 -b %2 -p ubx")
                            .arg(_gpsBenchPort).arg(_gpsBenchBaud);
    if (command.size() + 1 > MAVLINK_MSG_SERIAL_CONTROL_FIELD_DATA_LEN) {
        _finishGpsBench(tr("GPS recovery command is too long to send safely."));
        return;
    }

    // The outage can only be observed in telemetry if GPS data was arriving beforehand
    if (_gpsBenchLastFix.isValid() && _gpsBenchLastFix.elapsed() > 3000) {
        _gpsBenchLastFix.invalidate();
    }
    _gpsBenchOutageSeen = false;
    _gpsBenchPhase = GpsBenchPhase::Running;
    _gpsBenchOutput.clear();
    _gpsBenchMarker = QStringLiteral("QGC_DONE_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
    _gpsBenchStatus = tr("10-second bench cycle requested. Wait for recovery confirmation.");
    _gpsBenchTimeout.start(kGpsBenchRunTimeoutMs);
    _gpsBenchShellHold.setRemainingTime(kGpsBenchRunTimeoutMs);
    emit gpsBenchChanged();

    // Execute the bounded cycle in the onboard shell so recovery does not
    // depend on another GCS click or a local timer.
    sendCommand(command);
    _gpsBenchVerify.start(kGpsBenchVerifyDelayMs);
}

void MAVLinkConsoleController::_verifyGpsBenchRecovery()
{
    if (_gpsBenchPhase != GpsBenchPhase::Running) {
        _gpsBenchVerify.stop();
        return;
    }

    // Read-only, so it can be repeated until a complete response gets through the link
    _gpsBenchOutput.clear();
    _gpsBenchVerify.start(kGpsBenchVerifyRetryMs);
    sendCommand(QStringLiteral("\ngps status; echo %1").arg(_gpsBenchMarker));
}

void MAVLinkConsoleController::_resetGpsBench()
{
    _gpsBenchTimeout.stop();
    _gpsBenchVerify.stop();
    _gpsBenchPhase = GpsBenchPhase::Idle;
    _gpsBenchOutput.clear();
    _gpsBenchMarker.clear();
    _gpsBenchPort.clear();
    _gpsBenchBaud = 0;
    _gpsBenchPreparedAt.invalidate();
    _gpsBenchStatus.clear();
}

void MAVLinkConsoleController::_finishGpsBench(const QString &status, GpsBenchPhase phase)
{
    _gpsBenchTimeout.stop();
    _gpsBenchVerify.stop();
    _gpsBenchPhase = phase;
    _gpsBenchStatus = status;
    _gpsBenchOutput.clear();
    _gpsBenchMarker.clear();
    emit gpsBenchChanged();
}

void MAVLinkConsoleController::_receiveGpsBenchData(const QByteArray &data)
{
    if (!gpsBenchBusy()) {
        return;
    }

    _gpsBenchOutput += data;
    if (_gpsBenchOutput.size() > 32768) {
        _finishGpsBench(tr("Unexpected shell response. Verify GPS status."));
        return;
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

    static const QRegularExpression statusPattern(QStringLiteral(
        "status:\\s*(OK|NOT OK)\\s*,\\s*port:\\s*(/dev/ttyS[0-9]+)\\s*,\\s*baudrate:\\s*([0-9]+)"));
    const auto status = statusPattern.match(output);
    const bool singleUbx = output.contains(QStringLiteral("Main GPS"))
        && output.contains(QStringLiteral("protocol: UBX"))
        && !output.contains(QStringLiteral("Secondary GPS"));
    const bool shellError = output.contains(QStringLiteral("command not found"), Qt::CaseInsensitive)
        || output.contains(QStringLiteral("syntax error"), Qt::CaseInsensitive);

    if (_gpsBenchPhase == GpsBenchPhase::Checking) {
        if (!gpsBenchAvailable() || !singleUbx || !status.hasMatch()
            || status.captured(1) != QStringLiteral("OK") || shellError) {
            _finishGpsBench(tr("A healthy single UBX serial GPS could not be verified."));
            return;
        }
        bool validBaud = false;
        const int baud = status.captured(3).toInt(&validBaud);
        if (!validBaud || baud <= 0 || baud > 3000000) {
            _finishGpsBench(tr("GPS recovery baud rate could not be verified."));
            return;
        }
        _gpsBenchPort = status.captured(2);
        _gpsBenchBaud = baud;
        _gpsBenchPreparedAt.start();
        _finishGpsBench(tr("GPS driver verified. Ready for the disarmed bench cycle."), GpsBenchPhase::Prepared);
    } else {
        const bool recovered = singleUbx && status.hasMatch()
            && status.captured(2) == _gpsBenchPort && !shellError;
        if (!recovered && _gpsBenchTimeout.isActive()) {
            // The response may have been damaged by packet loss: keep verifying until the timeout
            _gpsBenchOutput.clear();
            return;
        }
        // "gps start" has completed, so the shell may be closed again
        _gpsBenchShellHold = QDeadlineTimer();
        if (!recovered) {
            _finishGpsBench(tr("GPS recovery not confirmed. Check hardware before proceeding."));
        } else if (!_gpsBenchOutageSeen) {
            _finishGpsBench(tr("GPS driver responds, but no GPS outage was observed. The test may not have run."));
        } else {
            _finishGpsBench(tr("GPS outage observed and driver responds again. Check GPS fix below."));
        }
    }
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

    const bool interrupted = _gpsBenchPhase == GpsBenchPhase::Running;
    _vehicle = vehicle;
    _resetGpsBench();
    if (interrupted) {
        _gpsBenchStatus = tr("Vehicle changed or disconnected during the test. Verify GPS status before proceeding.");
    }
    _gpsBenchGroundUpdate.invalidate();
    _gpsBenchDisarmedHeartbeat.invalidate();
    _gpsBenchLastFix.invalidate();
    emit gpsBenchChanged();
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
                mavlink_heartbeat_t heartbeat;
                mavlink_msg_heartbeat_decode(&message, &heartbeat);
                // Evaluated on heartbeats so that a dropped radio link is not mistaken for a GPS outage
                if (_gpsBenchPhase == GpsBenchPhase::Running && _gpsBenchLastFix.isValid()
                    && _gpsBenchLastFix.elapsed() >= kGpsBenchMinOutageMs) {
                    _gpsBenchOutageSeen = true;
                }
                if ((heartbeat.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) == 0) {
                    _gpsBenchDisarmedHeartbeat.start();
                } else {
                    _gpsBenchDisarmedHeartbeat.invalidate();
                    if (_gpsBenchPhase == GpsBenchPhase::Prepared) {
                        _finishGpsBench(tr("Vehicle armed. Check GPS again after disarming."));
                    }
                }
            } else if (message.msgid == MAVLINK_MSG_ID_GPS_RAW_INT) {
                mavlink_gps_raw_int_t gps;
                mavlink_msg_gps_raw_int_decode(&message, &gps);
                if (gps.fix_type != GPS_FIX_TYPE_NO_GPS
                    && !(_gpsBenchPhase == GpsBenchPhase::Running && !_gpsBenchLastFix.isValid())) {
                    _gpsBenchLastFix.start();
                }
                return;
            } else if (message.msgid == MAVLINK_MSG_ID_EXTENDED_SYS_STATE) {
                mavlink_extended_sys_state_t state;
                mavlink_msg_extended_sys_state_decode(&message, &state);
                if (state.landed_state == MAV_LANDED_STATE_ON_GROUND) {
                    _gpsBenchGroundUpdate.start();
                } else {
                    _gpsBenchGroundUpdate.invalidate();
                }
            } else {
                return;
            }
            emit gpsBenchChanged();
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
