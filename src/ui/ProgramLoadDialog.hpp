#pragma once
#include "application/ProgramInput.hpp"
#include "core/Machine.hpp"

#include <QDialog>

class QRadioButton;
class QTextEdit;
class QLineEdit;
class QLabel;
class QPushButton;

class ProgramLoadDialog : public QDialog {
    Q_OBJECT
public:
    explicit ProgramLoadDialog(QWidget* parent = nullptr);

public slots:
    void handleLoadResult(const LoadResult& result);
    void reject() override;

signals:
    void programReady(ProgramInput program);

private slots:
    void onInputTypeChanged();
    void onBrowseClicked();
    void onAcceptClicked();
    void updateObjectPc();

private:
    QRadioButton* radioHex_;
    QRadioButton* radioObject_;
    QTextEdit* textHexInput_;
    QLineEdit* lineFilePath_;
    QLineEdit* lineLoadAddress_;
    QLineEdit* lineInitialPc_;
    QLabel* labelObjectPc_;
    QLabel* labelError_;
    QLabel* labelFileError_;
    QLabel* labelLoadError_;
    QLabel* labelPcError_;
    QPushButton* btnBrowse_;
    QPushButton* btnOk_;
    QPushButton* btnCancel_;
    bool pending_ = false;

    void displayError(const InputFault& fault);
    void submitProgram(ProgramInput program);
};
