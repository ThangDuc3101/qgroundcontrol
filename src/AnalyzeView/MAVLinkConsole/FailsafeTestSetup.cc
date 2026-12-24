#include "FailsafeTestSetup.h"

#include "Fact.h"
#include "MultiVehicleManager.h"
#include "PX4FirmwarePlugin.h"
#include "ParameterManager.h"
#include "Vehicle.h"

#include <QtCore/QPair>

namespace {
const QString kGnssLossEnable = QStringLiteral("GLL_EN");

Fact* parameterFact(Vehicle* vehicle, const QString& name)
{
    ParameterManager* const manager = vehicle->parameterManager();
    if (!manager->parameterExists(ParameterManager::defaultComponentId, name)) {
        return nullptr;
    }
    return manager->getParameter(ParameterManager::defaultComponentId, name);
}
}  // namespace

FailsafeTestSetup::FailsafeTestSetup(QObject* parent) : QObject(parent)
{
    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this,
                   &FailsafeTestSetup::_activeVehicleChanged);
}

QList<FailsafeTestSetup::Requirement> FailsafeTestSetup::_requirements()
{
    return {
        {kGnssLossEnable, 1, false, false, 0, tr("orbit when GPS is lost in a mission")},
        {QStringLiteral("EKF2_NOAID_TOUT"), 20000000, false, false, 0, tr("hold position on INS for 20 s")},
        {QStringLiteral("COM_POS_FS_EPH"), 20, true, true, 0, tr("accept INS drift while GPS is lost")},
        {QStringLiteral("NAV_DLL_ACT"), 2, false, false, 0, tr("return when the datalink is lost")},
        {QStringLiteral("NAV_RCL_ACT"), 2, false, false, 0, tr("return when the RC signal is lost")},
        {QStringLiteral("COM_DISARM_PRFLT"), 60, true, true, 0.1, tr("time for the failsafe before auto-disarm")},
    };
}

bool FailsafeTestSetup::_isAccepted(const Requirement& requirement, double current)
{
    if (requirement.offAccepted && (current < requirement.disabledBelow)) {
        return true;
    }
    return requirement.orHigher ? (current >= requirement.value) : qFuzzyCompare(current, requirement.value);
}

QString FailsafeTestSetup::checkBlockReason() const
{
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    if (!vehicle) {
        return tr("Connect a vehicle first.");
    }
    if (!qobject_cast<PX4FirmwarePlugin*>(vehicle->firmwarePlugin())) {
        return tr("Only PX4 is supported.");
    }
    if (!vehicle->parameterManager()->parametersReady()) {
        return tr("Wait for the parameters to finish loading.");
    }
    if (!_unconfirmed.isEmpty() || vehicle->parameterManager()->pendingWrites()) {
        return tr("Parameters are being written. Check again in a moment.");
    }
    return QString();
}

QString FailsafeTestSetup::applyBlockReason() const
{
    const QString reason = checkBlockReason();
    if (!reason.isEmpty()) {
        return reason;
    }
    const Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    return (vehicle && vehicle->armed()) ? tr("Disarm the vehicle before changing parameters.") : QString();
}

QStringList FailsafeTestSetup::wrongParameters() const
{
    QStringList result;
    if (!checkBlockReason().isEmpty()) {
        return result;
    }
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    for (const Requirement& requirement : _requirements()) {
        const Fact* const fact = parameterFact(vehicle, requirement.name);
        if (fact && !_isAccepted(requirement, fact->rawValue().toDouble())) {
            result += QStringLiteral("%1: %2 → %3 (%4)")
                          .arg(requirement.name, fact->rawValue().toString(),
                               QString::number(requirement.value, 'f', 0), requirement.purpose);
        }
    }
    return result;
}

QStringList FailsafeTestSetup::notes() const
{
    QStringList result;
    if (!checkBlockReason().isEmpty()) {
        return result;
    }
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    for (const Requirement& requirement : _requirements()) {
        if (parameterFact(vehicle, requirement.name)) {
            continue;
        }
        result += (requirement.name == kGnssLossEnable)
                      ? tr("This firmware has no GPS loss orbit: the vehicle will not orbit when GPS is lost.")
                      : tr("%1 does not exist in this firmware.").arg(requirement.name);
    }
    return result;
}

int FailsafeTestSetup::apply()
{
    if (!applyBlockReason().isEmpty()) {
        return 0;
    }
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    ParameterManager* const manager = vehicle->parameterManager();
    (void) connect(manager, &ParameterManager::_paramSetSuccess, this, &FailsafeTestSetup::_writeSucceeded,
                   Qt::UniqueConnection);
    (void) connect(manager, &ParameterManager::_paramSetFailure, this, &FailsafeTestSetup::_writeFailed,
                   Qt::UniqueConnection);

    _failed.clear();
    QList<QPair<Fact*, double>> writes;
    for (const Requirement& requirement : _requirements()) {
        Fact* const fact = parameterFact(vehicle, requirement.name);
        if (fact && !_isAccepted(requirement, fact->rawValue().toDouble())) {
            writes.append({fact, requirement.value});
            _unconfirmed.append(requirement.name);
        }
    }
    for (const auto& [fact, value] : writes) {
        fact->setRawValue(value);
    }
    return static_cast<int>(writes.size());
}

void FailsafeTestSetup::_writeSucceeded(int componentId, const QString& name)
{
    Q_UNUSED(componentId);
    _writeAnswered(name, true);
}

void FailsafeTestSetup::_writeFailed(int componentId, const QString& name)
{
    Q_UNUSED(componentId);
    _writeAnswered(name, false);
}

void FailsafeTestSetup::_writeAnswered(const QString& name, bool success)
{
    if (_unconfirmed.removeAll(name) == 0) {
        return;
    }
    if (!success) {
        _failed.append(name);
    }
    if (_unconfirmed.isEmpty()) {
        emit applyFinished(_failed);
    }
}

void FailsafeTestSetup::_activeVehicleChanged()
{
    if (_unconfirmed.isEmpty()) {
        return;
    }
    _failed += _unconfirmed;
    _unconfirmed.clear();
    emit applyFinished(_failed);
}
