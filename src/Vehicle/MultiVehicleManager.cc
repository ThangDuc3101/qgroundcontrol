#include "MultiVehicleManager.h"
#include "Fact.h"
#include "MAVLinkProtocol.h"
#include "AppMessages.h"
#include "ParameterManager.h"
#include "SettingsManager.h"
#include "MavlinkSettings.h"
#include "FirmwareUpgradeSettings.h"
#include "QGCCorePlugin.h"
#include "QGCOptions.h"
#include "LinkManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "LinkInterface.h"
#include "QmlObjectListModel.h"
#ifdef Q_OS_IOS
#include "MobileScreenMgr.h"
#elif defined(Q_OS_ANDROID)
#include "AndroidInterface.h"
#endif
#include "QGCLoggingCategory.h"

#include <QtCore/QApplicationStatic>
#include <QtCore/QTimer>

QGC_LOGGING_CATEGORY(MultiVehicleManagerLog, "Vehicle.MultiVehicleManager")

Q_APPLICATION_STATIC(MultiVehicleManager, _multiVehicleManagerInstance);

MultiVehicleManager::MultiVehicleManager(QObject *parent)
    : QObject(parent)
    , _gcsHeartbeatTimer(new QTimer(this))
    , _vehicles(new QmlObjectListModel(this))
    , _selectedVehicles(new QmlObjectListModel(this))
{
    qCDebug(MultiVehicleManagerLog) << this;
}

MultiVehicleManager::~MultiVehicleManager()
{
    qCDebug(MultiVehicleManagerLog) << this;
}

MultiVehicleManager *MultiVehicleManager::instance()
{
    return _multiVehicleManagerInstance();
}

void MultiVehicleManager::init()
{
    if (_initialized) {
        return;
    }

    _offlineEditingVehicle = new Vehicle(Vehicle::MAV_AUTOPILOT_TRACK, Vehicle::MAV_TYPE_TRACK, this);

    (void) connect(MAVLinkProtocol::instance(), &MAVLinkProtocol::vehicleHeartbeatInfo, this, &MultiVehicleManager::_vehicleHeartbeatInfo);

    _gcsHeartbeatTimer->setInterval(kGCSHeartbeatRateMSecs);
    _gcsHeartbeatTimer->setSingleShot(false);
    (void) connect(_gcsHeartbeatTimer, &QTimer::timeout, this, &MultiVehicleManager::_sendGCSHeartbeat);
    _gcsHeartbeatTimer->start();

    // Never carry a paused heartbeat over to another vehicle
    (void) connect(this, &MultiVehicleManager::activeVehicleChanged, this, &MultiVehicleManager::stopDatalinkTest);

    _initialized = true;
}

void MultiVehicleManager::_vehicleHeartbeatInfo(LinkInterface* link, int vehicleId, int componentId, int vehicleFirmwareType, int vehicleType)
{
    if (componentId != MAV_COMP_ID_AUTOPILOT1) {
        // Don't create vehicles for components other than the autopilot
        qCDebug(MultiVehicleManagerLog) << "Ignoring heartbeat from unknown component port:vehicleId:componentId:fwType:vehicleType"
                                        << link->linkConfiguration()->name()
                                        << vehicleId
                                        << componentId
                                        << vehicleFirmwareType
                                        << vehicleType;
        return;
    }

#ifndef QGC_NO_ARDUPILOT_DIALECT
    // When you flash a new ArduCopter it does not set a FRAME_CLASS for some reason. This is the only ArduPilot variant which
    // works this way. Because of this the vehicle type is not known at first connection. In order to make QGC work reasonably
    // we assume ArduCopter for this case.
    if ((vehicleType == MAV_TYPE_GENERIC) && (vehicleFirmwareType == MAV_AUTOPILOT_ARDUPILOTMEGA)) {
        vehicleType = MAV_TYPE_QUADROTOR;
    }
#endif

    switch (vehicleType) {
    case MAV_TYPE_GCS:
    case MAV_TYPE_ONBOARD_CONTROLLER:
    case MAV_TYPE_GIMBAL:
    case MAV_TYPE_ADSB:
        // These are not vehicles, so don't create a vehicle for them
        return;
    default:
        break;
    }

    if ((_vehicles->count() > 0) && !QGCCorePlugin::instance()->options()->multiVehicleEnabled()) {
        return;
    }

    if (_ignoreVehicleIds.contains(vehicleId) || getVehicleById(vehicleId) || (vehicleId == 0)) {
        return;
    }

    qCDebug(MultiVehicleManagerLog) << "Adding new vehicle link:vehicleId:componentId:vehicleFirmwareType:vehicleType "
                                    << link->linkConfiguration()->name()
                                    << vehicleId
                                    << componentId
                                    << vehicleFirmwareType
                                    << vehicleType;

    if (vehicleId == MAVLinkProtocol::instance()->getSystemId()) {
        QGC::showAppMessage(tr("Warning: A vehicle is using the same system id as %1: %2").arg(QCoreApplication::applicationName()).arg(vehicleId));
    }

    Vehicle *const vehicle = new Vehicle(link, vehicleId, componentId, (MAV_AUTOPILOT)vehicleFirmwareType, (MAV_TYPE)vehicleType, this);
    (void) connect(vehicle->vehicleLinkManager(), &VehicleLinkManager::allLinksRemoved, this, &MultiVehicleManager::_deleteVehiclePhase1);
    (void) connect(vehicle->parameterManager(), &ParameterManager::parametersReadyChanged, this, &MultiVehicleManager::_vehicleParametersReadyChanged);

    _vehicles->append(vehicle);

    // Send QGC heartbeat ASAP, this allows PX4 to start accepting commands
    _sendGCSHeartbeat();

    SettingsManager::instance()->firmwareUpgradeSettings()->defaultFirmwareType()->setRawValue(vehicleFirmwareType);

    emit vehicleAdded(vehicle);

    if (_vehicles->count() > 1) {
        QGC::showAppMessage(tr("Connected to Vehicle %1").arg(vehicleId));
    } else {
        setActiveVehicle(vehicle);
    }

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    if (_vehicles->count() == 1) {
        qCDebug(MultiVehicleManagerLog) << "keepScreenOn";
        #if defined(Q_OS_ANDROID)
            AndroidInterface::setKeepScreenOn(true);
        #elif defined(Q_OS_IOS)
            MobileScreenMgr::setKeepScreenOn(true);
        #endif
    }
#endif
}

void MultiVehicleManager::_deleteVehiclePhase1(Vehicle *vehicle)
{
    qCDebug(MultiVehicleManagerLog) << Q_FUNC_INFO << vehicle;

    bool found = false;
    for (int i = 0; i < _vehicles->count(); i++) {
        if (_vehicles->get(i) == vehicle) {
            (void) _vehicles->removeAt(i);
            found = true;
            break;
        }
    }

    if (!found) {
        qCWarning(MultiVehicleManagerLog) << "Vehicle not found in map!";
        return;
    }

    deselectVehicle(vehicle->id());

    _setActiveVehicleAvailable(false);
    _setParameterReadyVehicleAvailable(false);
    emit vehicleRemoved(vehicle);

#if defined(Q_OS_ANDROID) || defined (Q_OS_IOS)
    if (_vehicles->count() == 0) {
        qCDebug(MultiVehicleManagerLog) << "restoreScreenOn";
        #if defined(Q_OS_ANDROID)
            AndroidInterface::setKeepScreenOn(false);
        #elif defined(Q_OS_IOS)
            MobileScreenMgr::setKeepScreenOn(false);
        #endif
    }
#endif

    // We must let the above signals flow through the system as well as get back to the main loop event queue
    // before we can actually delete the Vehicle. The reason is that Qml may be holding on to references to it.
    // Even though the above signals should unload any Qml which has references, that Qml will not be destroyed
    // until we get back to the main loop. So we set a short timer which will then fire after Qt has finished
    // doing all of its internal nastiness to clean up the Qml. This works for both the normal running case
    // as well as the unit testing case which of course has a different signal flow!
    QTimer::singleShot(20, this, [this, vehicle]() {
        _deleteVehiclePhase2(vehicle);
    });
}

void MultiVehicleManager::_deleteVehiclePhase2(Vehicle *vehicle)
{
    qCDebug(MultiVehicleManagerLog) << Q_FUNC_INFO << vehicle;

    /// Qml has been notified of vehicle about to go away and should be disconnected from it by now.
    /// This means we can now clear the active vehicle property and delete the Vehicle for real.

    Vehicle *newActiveVehicle = nullptr;
    if (_vehicles->count() > 0) {
        newActiveVehicle = qobject_cast<Vehicle*>(_vehicles->get(0));
    }

    _setActiveVehicle(newActiveVehicle);

    if (_activeVehicle) {
        _setActiveVehicleAvailable(true);
        if (_activeVehicle->parameterManager()->parametersReady()) {
            _setParameterReadyVehicleAvailable(true);
        }
    }

    vehicle->deleteLater();
}

void MultiVehicleManager::setActiveVehicle(Vehicle *vehicle)
{
    qCDebug(MultiVehicleManagerLog) << Q_FUNC_INFO << vehicle;

    if (vehicle != _activeVehicle) {
        if (_activeVehicle) {
            // The sequence of signals is very important in order to not leave Qml elements connected
            // to a non-existent vehicle.

            // First we must signal that there is no active vehicle available. This will disconnect
            // any existing ui from the currently active vehicle.
            _setActiveVehicleAvailable(false);
            _setParameterReadyVehicleAvailable(false);
        }

        QTimer::singleShot(20, this, [this, vehicle]() {
            _setActiveVehiclePhase2(vehicle);
        });
    }
}

void MultiVehicleManager::_setActiveVehiclePhase2(Vehicle *vehicle)
{
    qCDebug(MultiVehicleManagerLog) << Q_FUNC_INFO << vehicle;

    _setActiveVehicle(vehicle);

    if (_activeVehicle) {
        _setActiveVehicleAvailable(true);

        if (_activeVehicle->parameterManager()->parametersReady()) {
            _setParameterReadyVehicleAvailable(true);
        }
    }
}

void MultiVehicleManager::_vehicleParametersReadyChanged(bool parametersReady)
{
    ParameterManager *const paramMgr = qobject_cast<ParameterManager*>(sender());
    if (!paramMgr) {
        return;
    }

    if (paramMgr->vehicle() == _activeVehicle) {
        _setParameterReadyVehicleAvailable(parametersReady);
    }
}

QString MultiVehicleManager::datalinkTestBlockReason() const
{
    if (!_activeVehicle || (_vehicles->count() != 1)) {
        return tr("Connect exactly one vehicle.");
    }
    if (!SettingsManager::instance()->mavlinkSettings()->sendGCSHeartbeat()->rawValue().toBool()) {
        return tr("GCS heartbeats are turned off in the telemetry settings.");
    }

    ParameterManager *const parameterManager = _activeVehicle->parameterManager();
    if (!parameterManager->parametersReady()) {
        return tr("Wait for the vehicle parameters to load.");
    }
    if (!parameterManager->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("NAV_DLL_ACT"))
        || !parameterManager->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("COM_DL_LOSS_T"))) {
        return tr("This firmware does not support the datalink loss test.");
    }

    // Only allow Hold, Return and Land. The remaining actions stop the motors or do nothing.
    const int action = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("NAV_DLL_ACT"))->rawValue().toInt();
    if (action == 0) {
        return tr("Datalink loss failsafe is disabled. Set NAV_DLL_ACT to Hold or Return first.");
    }
    if ((action < 1) || (action > 3)) {
        return tr("NAV_DLL_ACT would stop the motors. Set it to Hold or Return first.");
    }
    if (!_activeVehicle->armed()) {
        return tr("Arm the vehicle first. PX4 only enters failsafe while armed, and refuses to arm while the datalink is off.");
    }

    return QString();
}

int MultiVehicleManager::datalinkTestDetectSecs() const
{
    if (!datalinkTestBlockReason().isEmpty()) {
        return 0;
    }
    return kPX4HeartbeatTimeoutSecs
           + _activeVehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("COM_DL_LOSS_T"))->rawValue().toInt();
}

int MultiVehicleManager::datalinkTestHoldSecs() const
{
    const QString failsafeDelay = QStringLiteral("COM_FAIL_ACT_T");
    if (!datalinkTestBlockReason().isEmpty()
        || !_activeVehicle->parameterManager()->parameterExists(ParameterManager::defaultComponentId, failsafeDelay)) {
        return 0;
    }
    return qRound(_activeVehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, failsafeDelay)->rawValue().toDouble());
}

QString MultiVehicleManager::datalinkTestWarning() const
{
    if (!datalinkTestBlockReason().isEmpty()) {
        return QString();
    }

    ParameterManager *const parameterManager = _activeVehicle->parameterManager();
    const QString autoDisarm = QStringLiteral("COM_DISARM_PRFLT");
    if (!_activeVehicle->flying() && parameterManager->parameterExists(ParameterManager::defaultComponentId, autoDisarm)) {
        const double secs = parameterManager->getParameter(ParameterManager::defaultComponentId, autoDisarm)->rawValue().toDouble();
        const int actionSecs = datalinkTestDetectSecs() + datalinkTestHoldSecs();
        if ((secs > 0) && (secs <= actionSecs)) {
            return tr("On the ground PX4 disarms %1 s after arming (COM_DISARM_PRFLT), but the failsafe action needs %2 s. Increase COM_DISARM_PRFLT first.").arg(secs).arg(actionSecs);
        }
    }
    return QString();
}

QString MultiVehicleManager::datalinkTestAction() const
{
    if (!datalinkTestBlockReason().isEmpty()) {
        return QString();
    }
    return _activeVehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("NAV_DLL_ACT"))->enumStringValue();
}

void MultiVehicleManager::startDatalinkTest()
{
    const int secs = datalinkTestDetectSecs();
    if (_datalinkTestActive || (secs <= 0)) {
        return;
    }

    qCDebug(MultiVehicleManagerLog) << "Pausing GCS heartbeats, failsafe expected after" << secs << "seconds";
    _datalinkTestDetectSecs = secs;
    _datalinkTestActive = true;
    _datalinkTestSawNormal = false;
    _datalinkTestFailsafeSeen = false;
    _datalinkTestElapsed.start();
    _datalinkTestStatus = tr("Datalink is OFF. Failsafe expected after about %1 s.").arg(secs);

    // Telemetry keeps arriving during the test, so the vehicle itself confirms the loss: PX4 reports
    // MAV_STATE_CRITICAL while armed in failsafe.
    Vehicle *const vehicle = _activeVehicle;
    _datalinkTestConnection = connect(vehicle, &Vehicle::mavlinkMessageReceived, this, [this, vehicle](const mavlink_message_t &message) {
        if ((message.msgid != MAVLINK_MSG_ID_HEARTBEAT) || (message.compid != vehicle->defaultComponentId())) {
            return;
        }
        mavlink_heartbeat_t heartbeat;
        mavlink_msg_heartbeat_decode(&message, &heartbeat);
        if (_datalinkTestFailsafeSeen) {
            return;
        }
        const qint64 elapsedSecs = _datalinkTestElapsed.elapsed() / 1000;
        if ((heartbeat.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) == 0) {
            if (!_datalinkTestSawNormal) {
                return;
            }
            _datalinkTestSawNormal = false;
            _datalinkTestStatus = tr("Vehicle DISARMED after %1 s, before any failsafe. PX4 refuses to arm until you turn the datalink ON.").arg(elapsedSecs);
        } else if (heartbeat.system_status == MAV_STATE_CRITICAL) {
            if (!_datalinkTestSawNormal) {
                return;
            }
            _datalinkTestFailsafeSeen = true;
            _datalinkTestStatus = tr("Datalink is OFF. FAILSAFE reported after %1 s.").arg(elapsedSecs);
        } else {
            _datalinkTestSawNormal = true;
            _datalinkTestStatus = (elapsedSecs > _datalinkTestDetectSecs + kDatalinkTestMarginSecs)
                ? tr("Datalink is OFF for %1 s but NO failsafe. Another ground station is probably still connected.").arg(elapsedSecs)
                : tr("Datalink is OFF for %1 s. Failsafe expected after about %2 s.").arg(elapsedSecs).arg(_datalinkTestDetectSecs);
        }
        emit datalinkTestChanged();
    });
    emit datalinkTestChanged();
}

void MultiVehicleManager::stopDatalinkTest()
{
    if (!_datalinkTestActive) {
        return;
    }

    qCDebug(MultiVehicleManagerLog) << "Resuming GCS heartbeats";
    _datalinkTestActive = false;
    (void) disconnect(_datalinkTestConnection);
    if (_datalinkTestFailsafeSeen) {
        _datalinkTestStatus = tr("Datalink is ON. Failsafe was reported, check the flight mode.");
    } else {
        _datalinkTestStatus = tr("Datalink is ON. No failsafe was reported.");
    }
    emit datalinkTestChanged();
    _sendGCSHeartbeat();
}

void MultiVehicleManager::_sendGCSHeartbeat()
{
    if (_datalinkTestActive) {
        return;
    }

    if (!SettingsManager::instance()->mavlinkSettings()->sendGCSHeartbeat()->rawValue().toBool()) {
        return;
    }

    const QList<SharedLinkInterfacePtr> sharedLinks = LinkManager::instance()->links();
    for (const SharedLinkInterfacePtr &link: sharedLinks) {
        if (!link->isConnected()) {
            continue;
        }

        const SharedLinkConfigurationPtr linkConfiguration = link->linkConfiguration();
        if (linkConfiguration->isHighLatency()) {
            continue;
        }

        mavlink_message_t message{};
        (void) mavlink_msg_heartbeat_pack_chan(
            MAVLinkProtocol::instance()->getSystemId(),
            MAVLinkProtocol::instance()->getComponentId(),
            link->mavlinkChannel(),
            &message,
            MAV_TYPE_GCS,
            MAV_AUTOPILOT_INVALID,
            MAV_MODE_MANUAL_ARMED,
            0,
            MAV_STATE_ACTIVE
        );

        link->sendMessageThreadSafe(message);
    }
}

void MultiVehicleManager::selectVehicle(int vehicleId)
{
    if(!_vehicleSelected(vehicleId)) {
        Vehicle *const vehicle = getVehicleById(vehicleId);
        _selectedVehicles->append(vehicle);
        return;
    }
}

void MultiVehicleManager::deselectVehicle(int vehicleId)
{
    for (int i = 0; i < _selectedVehicles->count(); i++) {
        Vehicle *const vehicle = qobject_cast<Vehicle*>(_selectedVehicles->get(i));
        if (vehicle->id() == vehicleId) {
            _selectedVehicles->removeAt(i);
            return;
        }
    }
}

void MultiVehicleManager::deselectAllVehicles()
{
    _selectedVehicles->clear();
}

bool MultiVehicleManager::_vehicleSelected(int vehicleId)
{
    for (int i = 0; i < _selectedVehicles->count(); i++) {
        Vehicle *const vehicle = qobject_cast<Vehicle*>(_selectedVehicles->get(i));
        if (vehicle->id() == vehicleId) {
            return true;
        }
    }
    return false;
}

Vehicle *MultiVehicleManager::getVehicleById(int vehicleId) const
{
    for (int i = 0; i < _vehicles->count(); i++) {
        Vehicle *const vehicle = qobject_cast<Vehicle*>(_vehicles->get(i));
        if (vehicle->id() == vehicleId) {
            return vehicle;
        }
    }

    return nullptr;
}

void MultiVehicleManager::_setActiveVehicle(Vehicle *vehicle)
{
    if (vehicle != _activeVehicle) {
        _activeVehicle = vehicle;
        emit activeVehicleChanged(vehicle);
    }
}

void MultiVehicleManager::_setActiveVehicleAvailable(bool activeVehicleAvailable)
{
    if (activeVehicleAvailable != _activeVehicleAvailable) {
        _activeVehicleAvailable = activeVehicleAvailable;
        emit activeVehicleAvailableChanged(activeVehicleAvailable);
    }
}

void MultiVehicleManager::_setParameterReadyVehicleAvailable(bool parametersReady)
{
    if (parametersReady != _parameterReadyVehicleAvailable) {
        _parameterReadyVehicleAvailable = parametersReady;
        parameterReadyVehicleAvailableChanged(parametersReady);
    }
}
