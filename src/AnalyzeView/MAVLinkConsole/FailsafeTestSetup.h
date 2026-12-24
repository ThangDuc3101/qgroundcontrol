#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

/// Checks the PX4 parameters needed by the GPS and datalink failsafe tests and corrects them on request
class FailsafeTestSetup : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit FailsafeTestSetup(QObject* parent = nullptr);

    /// @return Why the parameters can't be checked right now, empty if they can
    Q_INVOKABLE QString checkBlockReason() const;
    /// @return Why the parameters can't be changed right now, empty if they can
    Q_INVOKABLE QString applyBlockReason() const;
    /// @return One "NAME: current → required (purpose)" line for each parameter which has to change
    Q_INVOKABLE QStringList wrongParameters() const;
    /// @return Problems which can't be corrected by changing a parameter
    Q_INVOKABLE QStringList notes() const;
    /// Writes the required value of each wrong parameter. applyFinished is emitted once the vehicle has answered.
    ///     @return Number of parameters written
    Q_INVOKABLE int apply();

signals:
    /// @param failed Parameters which the vehicle did not confirm
    void applyFinished(const QStringList& failed);

private slots:
    void _writeSucceeded(int componentId, const QString& name);
    void _writeFailed(int componentId, const QString& name);
    void _activeVehicleChanged();

private:
    struct Requirement
    {
        QString name;
        double value;       ///< Value written if the current one is not acceptable
        bool orHigher;      ///< true: higher values are accepted as well
        bool offAccepted;   ///< true: the feature may be disabled with a value below disabledBelow
        double disabledBelow;
        QString purpose;
    };

    static QList<Requirement> _requirements();
    static bool _isAccepted(const Requirement& requirement, double current);
    void _writeAnswered(const QString& name, bool success);

    QStringList _unconfirmed;  ///< Written, but not answered by the vehicle yet
    QStringList _failed;
};
