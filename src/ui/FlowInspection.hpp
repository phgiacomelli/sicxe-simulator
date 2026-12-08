#pragma once

#include "application/ProgramFlowSession.hpp"

#include <QStringList>
#include <QWidget>
#include <functional>

class FlowTableModel;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableView;

class FlowInspection : public QWidget {
public:
    explicit FlowInspection(QWidget* parent = nullptr);
    void display(const flow::Session* session, std::optional<std::size_t> step = {});

private:
    struct Comparison {
        QString leftTitle;
        QString left;
        QString rightTitle;
        QString right;
        QString note{};
    };

    const flow::Session* session_{};
    std::optional<std::size_t> step_;
    FlowTableModel* model_;
    QLabel* summary_;
    QComboBox* views_;
    QTableView* table_;
    QPushButton* previous_;
    QPushButton* next_;
    QLabel* detailStatus_;
    QWidget* comparison_;
    QLabel* leftTitle_;
    QLabel* rightTitle_;
    QPlainTextEdit* left_;
    QPlainTextEdit* right_;
    std::function<Comparison(int)> compare_;

    void renderView();
    void selectDetail(int row);
    void updateDetail(int row);
    void rows(QStringList headings,
              int count,
              std::function<QString(int, int)> cell,
              std::function<Comparison(int)> compare = {});
    void objectRows(const std::string& records);
    void memoryRows(const ProgramInput& image);
    void expansion(const flow::Segment& segment, int view);
    void assembly(const flow::Segment& segment, bool secondPass, int view);
    void linkLayout(int view);
    void linkOutput(int view);
    void loadOutput(int view);
};
