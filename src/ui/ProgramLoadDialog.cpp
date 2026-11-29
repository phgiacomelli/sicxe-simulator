#include "ProgramLoadDialog.hpp"

#include "InputFaultText.hpp"
#include "application/HexParser.hpp"
#include "application/ObjectProgramReader.hpp"
#include "application/RawBinaryReader.hpp"

#include <QButtonGroup>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

namespace {

QString describeObjectError(const loader::LoadDiagnostic& error) {
    return QString::fromStdString(error.position.file) +
           QString(":%1:%2 — %3")
               .arg(error.position.record)
               .arg(error.position.column)
               .arg(QString::fromStdString(error.message));
}

QString formatPc(std::uint32_t pc) {
    return QString("%1").arg(pc, 6, 16, QLatin1Char('0')).toUpper();
}

} // namespace

ProgramLoadDialog::ProgramLoadDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Carregar Programa");
    resize(500, 400);

    radioHex_ = new QRadioButton("Texto Hexadecimal", this);
    auto* radioBin = new QRadioButton("Arquivo Binario", this);
    radioObject_ = new QRadioButton("Arquivo objeto relocável", this);
    radioObject_->setObjectName("objectInput");
    radioHex_->setChecked(true);

    auto* typeGroup = new QButtonGroup(this);
    typeGroup->addButton(radioHex_);
    typeGroup->addButton(radioBin);
    typeGroup->addButton(radioObject_);

    textHexInput_ = new QTextEdit(this);
    lineFilePath_ = new QLineEdit(this);
    lineFilePath_->setObjectName("programPath");

    btnBrowse_ = new QPushButton("Procurar...", this);

    auto* fileLayout = new QHBoxLayout;
    fileLayout->addWidget(lineFilePath_);
    fileLayout->addWidget(btnBrowse_);

    lineLoadAddress_ = new QLineEdit("0", this);
    lineLoadAddress_->setObjectName("loadAddress");
    lineInitialPc_ = new QLineEdit("0", this);
    lineInitialPc_->setObjectName("initialPc");
    labelObjectPc_ = new QLabel(this);
    labelObjectPc_->setObjectName("objectInitialPc");
    auto* pcLayout = new QHBoxLayout;
    pcLayout->addWidget(lineInitialPc_);
    pcLayout->addWidget(labelObjectPc_);

    labelError_ = new QLabel(this);
    labelError_->setStyleSheet("color: red; font-weight: bold;");
    labelFileError_ = new QLabel(this);
    labelFileError_->setStyleSheet("color: red;");
    labelFileError_->setTextFormat(Qt::PlainText);
    labelFileError_->setWordWrap(true);
    labelLoadError_ = new QLabel(this);
    labelPcError_ = new QLabel(this);
    labelLoadError_->setStyleSheet("color: red;");
    labelPcError_->setStyleSheet("color: red;");

    btnOk_ = new QPushButton("Carregar", this);
    btnCancel_ = new QPushButton("Cancelar", this);

    auto* btnLayout = new QHBoxLayout;
    btnLayout->addStretch();
    btnLayout->addWidget(btnOk_);
    btnLayout->addWidget(btnCancel_);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(radioHex_);
    mainLayout->addWidget(textHexInput_);
    mainLayout->addWidget(labelError_);
    mainLayout->addWidget(radioBin);
    mainLayout->addWidget(radioObject_);
    mainLayout->addLayout(fileLayout);
    mainLayout->addWidget(labelFileError_);

    auto* formLayout = new QFormLayout;
    formLayout->addRow("Endereço de Carga (Hex):", lineLoadAddress_);
    formLayout->addRow(QString(), labelLoadError_);
    formLayout->addRow("PC Inicial (Hex):", pcLayout);
    formLayout->addRow(QString(), labelPcError_);
    mainLayout->addLayout(formLayout);

    mainLayout->addLayout(btnLayout);

    connect(typeGroup, &QButtonGroup::buttonToggled, this, [this](QAbstractButton*, bool checked) {
        if (checked) {
            onInputTypeChanged();
        }
    });
    connect(btnBrowse_, &QPushButton::clicked, this, &ProgramLoadDialog::onBrowseClicked);
    connect(btnOk_, &QPushButton::clicked, this, &ProgramLoadDialog::onAcceptClicked);
    connect(btnCancel_, &QPushButton::clicked, this, &ProgramLoadDialog::reject);
    auto* pcPreviewTimer = new QTimer(this);
    pcPreviewTimer->setSingleShot(true);
    pcPreviewTimer->setInterval(200);
    connect(pcPreviewTimer, &QTimer::timeout, this, &ProgramLoadDialog::updateObjectPc);
    const auto schedulePcPreview = [this, pcPreviewTimer] {
        labelObjectPc_->clear();
        if (radioObject_->isChecked()) {
            labelFileError_->clear();
            pcPreviewTimer->start();
        }
    };
    connect(lineFilePath_, &QLineEdit::textChanged, this, schedulePcPreview);
    connect(lineLoadAddress_, &QLineEdit::textChanged, this, [this, schedulePcPreview] {
        if (radioObject_->isChecked()) {
            labelLoadError_->clear();
        }
        schedulePcPreview();
    });
    onInputTypeChanged();
}

void ProgramLoadDialog::onInputTypeChanged() {
    const bool isHex = radioHex_->isChecked();
    const bool isObject = radioObject_->isChecked();
    textHexInput_->setEnabled(isHex);
    lineFilePath_->setEnabled(!isHex);
    btnBrowse_->setEnabled(!isHex);
    lineInitialPc_->setVisible(!isObject);
    labelObjectPc_->setVisible(isObject);
    labelFileError_->clear();
    labelPcError_->clear();
    updateObjectPc();
}

void ProgramLoadDialog::onBrowseClicked() {
    const QString path =
        radioObject_->isChecked()
            ? QFileDialog::getOpenFileName(this,
                                           "Selecionar arquivo objeto",
                                           {},
                                           "Objeto SIC/XE (*.obj);;Todos os arquivos (*)")
            : QFileDialog::getOpenFileName(this, "Selecionar Arquivo Binario");
    if (!path.isEmpty()) {
        lineFilePath_->setText(path);
    }
}

void ProgramLoadDialog::updateObjectPc() {
    if (pending_ || !radioObject_->isChecked() || lineFilePath_->text().isEmpty()) {
        return;
    }
    bool loadOk;
    const auto address = lineLoadAddress_->text().toUInt(&loadOk, 16);
    if (loadOk) {
        const auto result =
            ObjectProgramReader::read(lineFilePath_->text().toStdU16String(), address);
        if (const auto* program = std::get_if<ProgramInput>(&result)) {
            labelObjectPc_->setText(formatPc(program->initialPc));
        } else {
            labelObjectPc_->clear();
        }
    }
}

void ProgramLoadDialog::onAcceptClicked() {
    if (pending_)
        return;
    labelError_->clear();
    labelFileError_->clear();
    labelLoadError_->clear();
    labelPcError_->clear();
    bool loadOk;
    bool pcOk = true;
    const bool isObject = radioObject_->isChecked();
    const auto loadAddress = lineLoadAddress_->text().toUInt(&loadOk, 16);
    const auto initialPc = isObject ? 0U : lineInitialPc_->text().toUInt(&pcOk, 16);

    if (!loadOk || !pcOk) {
        if (!loadOk)
            labelLoadError_->setText("Endereço de carga inválido.");
        if (!pcOk)
            labelPcError_->setText("PC inicial inválido.");
        return;
    }

    const auto path = lineFilePath_->text();
    if (!radioHex_->isChecked() && path.isEmpty()) {
        labelFileError_->setText(isObject ? "Selecione um arquivo objeto."
                                          : "Selecione um arquivo binário.");
        return;
    }
    if (isObject) {
        labelObjectPc_->clear();
        auto result = ObjectProgramReader::read(path.toStdU16String(), loadAddress);
        if (const auto* error = std::get_if<loader::LoadDiagnostic>(&result)) {
            labelFileError_->setText(describeObjectError(*error));
            return;
        }
        if (const auto* fault = std::get_if<InputFault>(&result)) {
            displayError(*fault);
            return;
        }
        auto& program = std::get<ProgramInput>(result);
        labelObjectPc_->setText(formatPc(program.initialPc));
        submitProgram(std::move(program));
        return;
    }

    ProgramInputResult result;
    if (radioHex_->isChecked()) {
        result =
            HexParser::parse(textHexInput_->toPlainText().toStdString(), loadAddress, initialPc);
    } else {
        result = RawBinaryReader::read(path.toStdString(), loadAddress, initialPc);
    }

    if (auto* fault = std::get_if<InputFault>(&result)) {
        displayError(*fault);
        return;
    }

    submitProgram(std::get<ProgramInput>(std::move(result)));
}

void ProgramLoadDialog::submitProgram(ProgramInput program) {
    pending_ = true;
    btnOk_->setEnabled(false);
    btnCancel_->setEnabled(false);
    emit programReady(std::move(program));
}

void ProgramLoadDialog::reject() {
    if (!pending_)
        QDialog::reject();
}

void ProgramLoadDialog::handleLoadResult(const LoadResult& result) {
    if (!pending_)
        return;
    pending_ = false;
    btnOk_->setEnabled(true);
    btnCancel_->setEnabled(true);
    if (const auto* fault = std::get_if<LoadFault>(&result)) {
        QString message;
        switch (fault->code) {
            case LoadFaultCode::EmptyProgram:
                labelError_->setText("Programa vazio.");
                return;
            case LoadFaultCode::LoadAddressOutOfRange:
                message = "Endereço de carga fora da memória.";
                labelLoadError_->setText(message);
                return;
            case LoadFaultCode::ProgramExceedsMemory:
                labelLoadError_->setText("Programa ultrapassa o fim da memória.");
                return;
            case LoadFaultCode::InitialPcOutOfRange:
                labelPcError_->setText("PC inicial fora da memória ou da arquitetura.");
                return;
        }
    }
    accept();
}

void ProgramLoadDialog::displayError(const InputFault& fault) {
    const bool fileError =
        fault.code == InputFaultCode::OpenFailed || fault.code == InputFaultCode::ReadFailed;
    (fileError ? labelFileError_ : labelError_)->setText(inputFaultMessage(fault));
}
