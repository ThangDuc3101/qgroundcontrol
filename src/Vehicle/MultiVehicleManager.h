#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtQmlIntegration/QtQmlIntegration>

class LinkInterface;
class Vehicle;
class QmlObjectListModel;
class QTimer;

class MultiVehicleManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("QmlObjectListModel.h")
    Q_MOC_INCLUDE("LinkInterface.h")
    Q_MOC_INCLUDE("Vehicle.h")
    Q_PROPERTY(bool                 activeVehicleAvailable          READ activeVehicleAvailable                                             NOTIFY activeVehicleAvailableChanged)
    Q_PROPERTY(bool                 parameterReadyVehicleAvailable  READ parameterReadyVehicleAvailable                                     NOTIFY parameterReadyVehicleAvailableChanged)
    Q_PROPERTY(Vehicle              *activeVehicle                  READ activeVehicle                      WRITE setActiveVehicle          NOTIFY activeVehicleChanged)
    Q_PROPERTY(QmlObjectListModel   *vehicles                       READ vehicles                                                           CONSTANT)
    Q_PROPERTY(QmlObjectListModel   *selectedVehicles               READ selectedVehicles                                                   CONSTANT)
    Q_PROPERTY(Vehicle              *offlineEditingVehicle          READ offlineEditingVehicle                                              CONSTANT)
    Q_PROPERTY(bool                 datalinkTestActive              READ datalinkTestActive                                                 NOTIFY datalinkTestChanged)
    Q_PROPERTY(QString              datalinkTestStatus              READ datalinkTestStatus                                                 NOTIFY datalinkTestChanged)

public:
    explicit MultiVehicleManager(QObject *parent = nullptr);
    ~MultiVehicleManager();

    static MultiVehicleManager *instance();

    void init();
    Q_INVOKABLE Vehicle *getVehicleById(int vehicleId) const;
    Q_INVOKABLE void      selectVehicle(int vehicleId);
    Q_INVOKABLE void    deselectVehicle(int vehicleId);
    Q_INVOKABLE void    deselectAllVehicles();

    /// @return Why the datalink loss test can't be started, empty if it can
    Q_INVOKABLE QString datalinkTestBlockReason() const;
    /// @return Seconds until the vehicle is expected to enter failsafe. PX4 first holds for COM_FAIL_ACT_T.
    Q_INVOKABLE int datalinkTestDetectSecs() const;
    /// @return Why no failsafe is to be expected in the current vehicle state, empty if one is
    Q_INVOKABLE QString datalinkTestWarning() const;
    /// @return Seconds the vehicle holds before it executes the failsafe action
    Q_INVOKABLE int datalinkTestHoldSecs() const;
    /// @return Failsafe action configured on the vehicle
    Q_INVOKABLE QString datalinkTestAction() const;
    /// Pauses GCS heartbeats until stopDatalinkTest() so the vehicle sees a datalink loss. Telemetry and manual control are not affected.
    Q_INVOKABLE void startDatalinkTest();
    Q_INVOKABLE void stopDatalinkTest();
    bool datalinkTestActive() const { return _datalinkTestActive; }
    QString datalinkTestStatus() const { return _datalinkTestStatus; }
    QmlObjectListModel *vehicles() const { return _vehicles; }
    QmlObjectListModel *selectedVehicles() const { return _selectedVehicles; }
    Vehicle *offlineEditingVehicle() const { return _offlineEditingVehicle; }
    Vehicle *activeVehicle() const { return _activeVehicle; }
    void setActiveVehicle(Vehicle *vehicle);
    bool activeVehicleAvailable() const { return _activeVehicleAvailable; }
    bool parameterReadyVehicleAvailable() const { return _parameterReadyVehicleAvailable; }

signals:
    void vehicleAdded(Vehicle *vehicle);
    void vehicleRemoved(Vehicle *vehicle);
    void activeVehicleAvailableChanged(bool activeVehicleAvailable);
    void parameterReadyVehicleAvailableChanged(bool parameterReadyVehicleAvailable);
    void activeVehicleChanged(Vehicle *activeVehicle);
    void datalinkTestChanged();

private slots:
    void _deleteVehiclePhase1(Vehicle *vehicle); /// This slot is connected to the Vehicle::allLinksDestroyed signal such that the Vehicle is deleted and all other right things happen when the Vehicle goes away.
    void _deleteVehiclePhase2(Vehicle *vehicle);
    void _setActiveVehiclePhase2(Vehicle *vehicle);
    void _vehicleParametersReadyChanged(bool parametersReady);
    void _sendGCSHeartbeat();
    void _vehicleHeartbeatInfo(LinkInterface *link, int vehicleId, int componentId, int vehicleFirmwareType, int vehicleType);

private:
    bool _vehicleExists(int vehicleId);
    bool _vehicleSelected(int vehicleId);
    void _setActiveVehicle(Vehicle *vehicle);
    void _setActiveVehicleAvailable(bool activeVehicleAvailable);
    void _setParameterReadyVehicleAvailable(bool parametersReady);

    QTimer *_gcsHeartbeatTimer = nullptr;           ///< Timer to emit heartbeats
    QmlObjectListModel *_vehicles = nullptr;
    QmlObjectListModel *_selectedVehicles = nullptr;
    Vehicle *_offlineEditingVehicle = nullptr;      ///< Disconnected vechicle used for offline editing
    bool _activeVehicleAvailable = false;           ///< true: An active vehicle is available
    bool _parameterReadyVehicleAvailable = false;   ///< true: An active vehicle with ready parameters is available
    Vehicle *_activeVehicle = nullptr;              ///< Currently active vehicle from a ui perspective
    QList<int> _ignoreVehicleIds;                   ///< List of vehicle id for which we ignore further communication
    bool _initialized = false;
    bool _datalinkTestActive = false;               ///< true: GCS heartbeats are paused
    int _datalinkTestDetectSecs = 0;
    QElapsedTimer _datalinkTestElapsed;
    QString _datalinkTestStatus;
    QMetaObject::Connection _datalinkTestConnection;
    bool _datalinkTestSawNormal = false;            ///< Vehicle was armed without failsafe during the test
    bool _datalinkTestFailsafeSeen = false;

    static constexpr int kGCSHeartbeatRateMSecs = 1000;  ///< Heartbeat rate
    static constexpr int kPX4HeartbeatTimeoutSecs = 3;   ///< PX4 only starts COM_DL_LOSS_T once a link had no heartbeat for 2.5 s
    static constexpr int kDatalinkTestMarginSecs = 5;    ///< Tolerance before a missing failsafe is reported
};
