#pragma once

#include "BaseClasses/VehicleTest.h"

/// Tests checking and correcting the parameters of the GPS and datalink failsafe tests
class FailsafeTestSetupTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void _wrongParametersAreCorrectedTest();
    void _acceptedValuesAreKeptTest();
    void _armedVehicleIsNotChangedTest();
    void _unconfirmedWriteIsReportedTest();

private:
    double _value(const QString& name);
    void _set(const QString& name, double value);
};
