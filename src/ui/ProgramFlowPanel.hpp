#pragma once

#include "application/ProgramFlowSession.hpp"
#include "core/Machine.hpp"

#include <QStringList>
#include <QWidget>
#include <memory>

class FlowInspection;
class QComboBox;
class QFutureWatcherBase;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class ProgramFlowPanel : public QWidget {
    Q_OBJECT
public:
    explicit ProgramFlowPanel(QWidget* parent = nullptr);
    ~ProgramFlowPanel() override;
    void handleLoadResult(const LoadResult& result);

signals:
    void loadRequested(ProgramInput program);

private:
    QStringList paths_;
    std::shared_ptr<flow::Session> session_;
    QListWidget* sources_;
    QListWidget* steps_;
    QComboBox* mode_;
    QLineEdit* address_;
    QLabel* addressHelp_;
    QLabel* status_;
    QLabel* diagnostic_;
    QLabel* placement_;
    QPushButton* remove_;
    QPushButton* up_;
    QPushButton* down_;
    QPushButton* start_;
    QPushButton* next_;
    QPushButton* reset_;
    QPushButton* export_;
    QPushButton* load_;
    FlowInspection* inspection_;
    QFutureWatcherBase* task_{};
    bool pendingLoad_{};

    void refreshSources(int selected);
    void invalidatePreparation();
    void refreshControls();
    void refreshSteps(int selected);
    void inspect(int row);
    void openSources();
    void moveSource(int difference);
    void startPreparation();
    void advance();
    void exportCurrent();
    void exportExpansions(std::optional<std::size_t> segment);
    void saveArtifact(const QString& suggestedName, const QString& filter, std::string_view data);
};
