#include "ProgramFlowPanel.hpp"

#include "FlowInspection.hpp"
#include "macros/ExpandedSourceFile.hpp"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <filesystem>
#include <utility>

namespace {

QString hex(std::uint32_t value) {
    return QString("%1").arg(value, 6, 16, QLatin1Char('0')).toUpper();
}

QString operationName(flow::Operation operation) {
    switch (operation) {
        case flow::Operation::Expand:
            return "Macros";
        case flow::Operation::AssembleOne:
            return "Montador · passagem 1";
        case flow::Operation::AssembleTwo:
            return "Montador · passagem 2";
        case flow::Operation::LinkOne:
            return "Ligador · passagem 1";
        case flow::Operation::LinkTwo:
            return "Ligador · passagem 2";
        case flow::Operation::PrepareLoad:
            return "Preparar a carga";
    }
    return {};
}

QString stageName(const flow::Step& step, std::size_t count) {
    auto name = operationName(step.operation);
    if (step.segment)
        name += QString("\nSegmento %1 de %2").arg(*step.segment + 1).arg(count);
    return name;
}

std::filesystem::path pathFor(const QString& path) {
    return std::filesystem::path(path.toStdU16String());
}

flow::Source readSource(const QString& path) {
    flow::Source source{
        (path.startsWith(":/") ? QFileInfo(path).fileName() : path).toStdString(), {}, {}};
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
        source.readError = "Não foi possível abrir o fonte.";
        return source;
    }
    const auto content = file.readAll();
    if (file.error() != QFileDevice::NoError)
        source.readError = file.errorString().toStdString();
    else
        source.text = content.toStdString();
    return source;
}

QString describe(const flow::Diagnostic& diagnostic) {
    const auto& where = diagnostic.position;
    QString location = QString::fromStdString(where.file);
    if (where.record != 0 && !location.isEmpty())
        location += QString(":%1:%2").arg(where.record).arg(where.column);
    return location.isEmpty() ? QString::fromStdString(diagnostic.message)
                              : location + " — " + QString::fromStdString(diagnostic.message);
}

} // namespace

ProgramFlowPanel::ProgramFlowPanel(QWidget* parent) : QWidget(parent) {
    Q_INIT_RESOURCE(ProgramFlowExamples);
    setObjectName("programFlowPanel");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);

    auto* sourcesLayout = new QVBoxLayout;
    auto* sourceLabel = new QLabel("Fontes em ordem de ligação", this);
    sources_ = new QListWidget(this);
    sources_->setObjectName("flowSources");
    sources_->setMaximumHeight(106);
    sourceLabel->setBuddy(sources_);
    auto* sourceButtons = new QHBoxLayout;
    auto* add = new QPushButton("Adicionar arquivos", this);
    add->setObjectName("flowAddSources");
    remove_ = new QPushButton("Remover", this);
    remove_->setObjectName("flowRemoveSource");
    up_ = new QPushButton("Subir", this);
    up_->setObjectName("flowMoveSourceUp");
    down_ = new QPushButton("Descer", this);
    down_->setObjectName("flowMoveSourceDown");
    for (auto* button : {add, remove_, up_, down_})
        sourceButtons->addWidget(button);
    sourceButtons->addStretch();
    sourcesLayout->addWidget(sourceLabel);
    sourcesLayout->addWidget(sources_);
    sourcesLayout->addLayout(sourceButtons);

    auto* settings = new QFormLayout;
    mode_ = new QComboBox(this);
    mode_->setObjectName("flowLinkMode");
    mode_->addItems({"Relocável", "Absoluto"});
    address_ = new QLineEdit("100", this);
    address_->setObjectName("flowLoadAddress");
    address_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    addressHelp_ = new QLabel(this);
    addressHelp_->setWordWrap(true);
    auto* example = new QPushButton("Abrir exemplo da demonstração", this);
    example->setObjectName("flowExample");
    settings->addRow("Modo de ligação", mode_);
    settings->addRow("Endereço de carga (hex)", address_);
    settings->addRow(addressHelp_);
    settings->addRow(example);
    auto* top = new QHBoxLayout;
    top->setSpacing(24);
    top->addLayout(sourcesLayout, 3);
    top->addLayout(settings, 2);
    top->setAlignment(settings, Qt::AlignTop);
    layout->addLayout(top);

    auto* splitter = new QSplitter(this);
    auto* progress = new QWidget(splitter);
    auto* progressLayout = new QVBoxLayout(progress);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    auto* progressLabel = new QLabel("Etapas", progress);
    steps_ = new QListWidget(progress);
    steps_->setObjectName("flowSteps");
    steps_->setMinimumWidth(186);
    steps_->setAlternatingRowColors(true);
    progressLabel->setBuddy(steps_);
    progressLayout->addWidget(progressLabel);
    progressLayout->addWidget(steps_);
    auto* results = new QWidget(splitter);
    auto* resultsLayout = new QVBoxLayout(results);
    resultsLayout->setContentsMargins(6, 0, 0, 0);
    diagnostic_ = new QLabel(results);
    diagnostic_->setObjectName("flowDiagnostic");
    diagnostic_->setTextFormat(Qt::PlainText);
    diagnostic_->setWordWrap(true);
    inspection_ = new FlowInspection(results);
    resultsLayout->addWidget(diagnostic_);
    resultsLayout->addWidget(inspection_, 1);
    splitter->addWidget(progress);
    splitter->addWidget(results);
    splitter->setCollapsible(0, false);
    splitter->setCollapsible(1, false);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({225, 900});
    layout->addWidget(splitter, 1);

    status_ = new QLabel(this);
    status_->setObjectName("flowStatus");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    placement_ = new QLabel(this);
    placement_->setObjectName("flowPlacement");
    placement_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    start_ = new QPushButton("Iniciar", this);
    start_->setObjectName("flowStart");
    next_ = new QPushButton("Próxima etapa", this);
    next_->setObjectName("flowNext");
    reset_ = new QPushButton("Reiniciar preparação", this);
    reset_->setObjectName("flowReset");
    export_ = new QPushButton("Exportar", this);
    export_->setObjectName("flowExport");
    load_ = new QPushButton("Carregar na VM", this);
    load_->setObjectName("flowLoad");
    auto* footer = new QHBoxLayout;
    footer->addWidget(start_);
    footer->addWidget(next_);
    footer->addWidget(reset_);
    footer->addStretch();
    footer->addWidget(placement_);
    footer->addWidget(export_);
    footer->addWidget(load_);
    layout->addWidget(status_);
    layout->addLayout(footer);

    connect(add, &QPushButton::clicked, this, &ProgramFlowPanel::openSources);
    connect(example, &QPushButton::clicked, this, [this] {
        paths_ = {":/program-flow/main.asm", ":/program-flow/twice.asm"};
        invalidatePreparation();
        refreshSources(0);
    });
    connect(remove_, &QPushButton::clicked, this, [this] {
        const int row = sources_->currentRow();
        if (row < 0)
            return;
        paths_.removeAt(row);
        invalidatePreparation();
        refreshSources(std::min(row, static_cast<int>(paths_.size()) - 1));
    });
    connect(up_, &QPushButton::clicked, this, [this] { moveSource(-1); });
    connect(down_, &QPushButton::clicked, this, [this] { moveSource(1); });
    connect(sources_, &QListWidget::currentRowChanged, this, &ProgramFlowPanel::refreshControls);
    connect(steps_, &QListWidget::currentRowChanged, this, &ProgramFlowPanel::inspect);
    connect(mode_, &QComboBox::currentIndexChanged, this, &ProgramFlowPanel::invalidatePreparation);
    connect(address_, &QLineEdit::textChanged, this, [this] {
        if (session_ && session_->mode() == flow::Mode::Relocatable && session_->program()) {
            inspection_->display(nullptr);
            session_->invalidateRelocatableLoad();
            refreshSteps(static_cast<int>(session_->completed()) - 1);
        }
        refreshControls();
    });
    connect(start_, &QPushButton::clicked, this, &ProgramFlowPanel::startPreparation);
    connect(next_, &QPushButton::clicked, this, &ProgramFlowPanel::advance);
    connect(reset_, &QPushButton::clicked, this, &ProgramFlowPanel::invalidatePreparation);
    connect(export_, &QPushButton::clicked, this, &ProgramFlowPanel::exportCurrent);
    connect(load_, &QPushButton::clicked, this, [this] {
        if (pendingLoad_ || task_ || !session_ || !session_->program())
            return;
        pendingLoad_ = true;
        setEnabled(false);
        status_->setText("Carregando na Máquina Virtual…");
        emit loadRequested(*session_->program());
    });
    refreshControls();
}

ProgramFlowPanel::~ProgramFlowPanel() {
    if (task_) {
        task_->disconnect(this);
    }
}

void ProgramFlowPanel::refreshSources(int selected) {
    const QSignalBlocker block(sources_);
    sources_->clear();
    for (int index = 0; index < paths_.size(); ++index) {
        auto name = QFileInfo(paths_[index]).fileName();
        if (session_ && static_cast<std::size_t>(index) < session_->modules().size())
            name += "  ·  " + QString::fromStdString(session_->modules()[index].header.name);
        auto* item = new QListWidgetItem(name, sources_);
        item->setToolTip(paths_[index].startsWith(":/") ? QFileInfo(paths_[index]).fileName()
                                                        : paths_[index]);
    }
    sources_->setCurrentRow(selected);
    refreshControls();
}

void ProgramFlowPanel::invalidatePreparation() {
    inspection_->display(nullptr);
    session_.reset();
    refreshSteps(-1);
    refreshSources(sources_->currentRow());
}

void ProgramFlowPanel::refreshControls() {
    const int row = sources_->currentRow();
    remove_->setEnabled(row >= 0);
    up_->setEnabled(row > 0);
    down_->setEnabled(row >= 0 && row + 1 < paths_.size());
    start_->setEnabled(!paths_.empty() && !session_);
    reset_->setEnabled(static_cast<bool>(session_));
    const bool absolute = mode_->currentIndex() == 1;
    const auto* image = session_ ? session_->program() : nullptr;
    const bool ready = image != nullptr;
    const flow::Step* step = nullptr;
    if (session_ && session_->completed() < session_->steps().size())
        step = &session_->steps()[session_->completed()];
    const bool canAdvance = step && (!session_->failure() || session_->failure()->retryable);
    next_->setEnabled(canAdvance);
    load_->setVisible(ready);
    placement_->setVisible(ready);
    if (ready)
        placement_->setText(
            QString("Carga %1   PC %2").arg(hex(image->loadAddress), hex(image->initialPc)));
    address_->setEnabled(absolute ? !session_ || !session_->absoluteImage()
                                  : session_ && session_->combinedObject());
    addressHelp_->setText(absolute ? "A carga é aplicada na segunda passagem do ligador."
                                   : "Escolha a carga após gerar o objeto combinado.");
    if (canAdvance) {
        auto next = stageName(*step, paths_.size());
        status_->setText(QString("Próxima operação — %1").arg(next.replace('\n', " · ")));
    } else if (ready) {
        status_->setText("Imagem pronta. Carregue na VM para executar.");
    } else if (session_ && session_->failure()) {
        status_->setText(
            "Preparação interrompida. Os resultados anteriores continuam disponíveis.");
    } else {
        status_->clear();
    }
}

void ProgramFlowPanel::refreshSteps(int selected) {
    const QSignalBlocker block(steps_);
    steps_->clear();
    if (session_) {
        for (std::size_t index = 0; index < session_->steps().size(); ++index) {
            const auto& step = session_->steps()[index];
            const bool failed = index == session_->completed() && session_->failure();
            const auto state = index < session_->completed() ? "✓ " : failed ? "! " : "· ";
            auto* item = new QListWidgetItem(state + stageName(step, paths_.size()), steps_);
            if (index > session_->completed())
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        }
    }
    steps_->setCurrentRow(selected);
    inspect(selected);
    refreshControls();
}

void ProgramFlowPanel::inspect(int row) {
    diagnostic_->clear();
    diagnostic_->hide();
    export_->setEnabled(false);
    if (!session_ || row < 0 || static_cast<std::size_t>(row) >= session_->steps().size()) {
        inspection_->display(session_.get());
        return;
    }
    const auto index = static_cast<std::size_t>(row);
    const auto& step = session_->steps()[index];
    const bool failed = index == session_->completed() && session_->failure();
    if (failed) {
        QStringList errors;
        for (const auto& error : session_->failure()->diagnostics)
            errors.push_back(describe(error));
        diagnostic_->setText(errors.join('\n'));
        diagnostic_->show();
    }
    if (index >= session_->completed()) {
        const bool linkDetails = failed && step.operation == flow::Operation::LinkTwo &&
                                 session_->linked() && session_->linked()->succeeded();
        inspection_->display(session_.get(), linkDetails ? std::optional{index} : std::nullopt);
        return;
    }
    inspection_->display(session_.get(), index);
    export_->setEnabled(step.operation == flow::Operation::Expand ||
                        step.operation == flow::Operation::AssembleTwo ||
                        step.operation == flow::Operation::LinkTwo ||
                        step.operation == flow::Operation::PrepareLoad);
}

void ProgramFlowPanel::openSources() {
    const auto selected = QFileDialog::getOpenFileNames(
        this, "Adicionar fontes", {}, "Assembly SIC/XE (*.asm *.ASM);;Todos os arquivos (*)");
    if (!selected.empty()) {
        const auto firstNew = paths_.size();
        paths_.append(selected);
        invalidatePreparation();
        refreshSources(firstNew);
    }
}

void ProgramFlowPanel::moveSource(int difference) {
    const int row = sources_->currentRow();
    const int destination = row + difference;
    if (row >= 0 && destination >= 0 && destination < paths_.size()) {
        paths_.move(row, destination);
        invalidatePreparation();
        refreshSources(destination);
    }
}

void ProgramFlowPanel::startPreparation() {
    if (task_ || pendingLoad_ || session_ || paths_.empty())
        return;
    using Result = std::shared_ptr<flow::Session>;
    auto* watcher = new QFutureWatcher<Result>(this);
    task_ = watcher;
    setEnabled(false);
    status_->setText("Lendo os fontes…");
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        task_ = nullptr;
        setEnabled(true);
        try {
            session_ = watcher->result();
            refreshSteps(0);
        } catch (const std::exception&) {
            status_->setText("Não foi possível iniciar a preparação.");
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([paths = paths_, absolute = mode_->currentIndex() == 1] {
        std::vector<flow::Source> sources;
        sources.reserve(paths.size());
        for (const auto& path : paths)
            sources.push_back(readSource(path));
        return std::make_shared<flow::Session>(
            std::move(sources), absolute ? flow::Mode::Absolute : flow::Mode::Relocatable);
    }));
}

void ProgramFlowPanel::advance() {
    if (task_ || pendingLoad_ || !session_ || !next_->isEnabled())
        return;
    bool valid;
    const auto address = address_->text().toUInt(&valid, 16);
    const auto action = static_cast<int>(session_->completed());
    auto* watcher = new QFutureWatcher<bool>(this);
    task_ = watcher;
    inspection_->display(nullptr);
    setEnabled(false);
    status_->setText(operationName(session_->steps()[action].operation) + " em execução…");
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, action] {
        task_ = nullptr;
        setEnabled(true);
        try {
            watcher->result();
            refreshSources(sources_->currentRow());
            refreshSteps(action);
        } catch (const std::exception&) {
            invalidatePreparation();
            status_->setText("A operação foi interrompida. Inicie uma nova preparação.");
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([session = session_, address, valid] {
        return session->advance(valid ? std::optional{address} : std::nullopt);
    }));
}

void ProgramFlowPanel::handleLoadResult(const LoadResult& result) {
    if (!pendingLoad_)
        return;
    pendingLoad_ = false;
    setEnabled(true);
    if (std::holds_alternative<LoadSuccess>(result)) {
        status_->setText("Programa carregado na Máquina Virtual.");
    } else {
        status_->setText("A imagem excede os limites da Máquina Virtual. Confira a carga e o PC.");
    }
}

void ProgramFlowPanel::exportCurrent() {
    const int selected = steps_->currentRow();
    if (!session_ || selected < 0 || static_cast<std::size_t>(selected) >= session_->completed())
        return;
    const auto& step = session_->steps()[selected];
    if (step.operation == flow::Operation::Expand) {
        QMenu menu(this);
        auto* single = menu.addAction("Expansão deste segmento");
        auto* all = menu.addAction("Todas as expansões concluídas");
        const auto* chosen = menu.exec(export_->mapToGlobal(QPoint(0, export_->height())));
        if (chosen == single)
            exportExpansions(step.segment);
        else if (chosen == all)
            exportExpansions(std::nullopt);
        return;
    }
    const QString objectFilter = "Objeto SIC/XE (*.obj)";
    if (step.operation == flow::Operation::AssembleTwo) {
        const auto& module = session_->modules()[*step.segment];
        saveArtifact(QString::fromStdString(module.header.name) + ".obj",
                     objectFilter,
                     session_->segments()[*step.segment].objectRecords);
        return;
    }
    if (step.operation == flow::Operation::LinkTwo && session_->combinedObject()) {
        saveArtifact("linked.obj", objectFilter, session_->combinedObject()->records);
        return;
    }
    const auto* image = step.operation == flow::Operation::LinkTwo ? session_->absoluteImage()
                                                                   : session_->program();
    if (image) {
        saveArtifact("linked.bin",
                     "Imagem binária (*.bin)",
                     {reinterpret_cast<const char*>(image->bytes.data()), image->bytes.size()});
    }
}

void ProgramFlowPanel::exportExpansions(std::optional<std::size_t> segment) {
    const auto root = QFileDialog::getExistingDirectory(
        this,
        segment ? "Pasta de destino de MASMAPRG.ASM" : "Pasta para as expansões por segmento");
    if (root.isEmpty())
        return;
    std::vector<std::filesystem::path> protectedPaths;
    for (const auto& source : paths_)
        if (!source.startsWith(":/"))
            protectedPaths.push_back(pathFor(source));
    for (std::size_t index = 0; index < session_->segments().size(); ++index) {
        const auto& item = session_->segments()[index];
        if (!item.expansion || (segment && index != *segment))
            continue;
        auto destination = root;
        if (!segment) {
            const auto name = QString("segmento-%1").arg(index + 1);
            const QDir directory(root);
            destination = directory.filePath(name);
            const QFileInfo existing(destination);
            if (existing.isSymLink() || (!existing.isDir() && !directory.mkdir(name))) {
                status_->setText("Não foi possível preparar a pasta " + destination);
                return;
            }
        }
        const auto result = macro::publishExpandedSourceTo(
            item.expansion->expandedText, pathFor(destination), protectedPaths);
        if (const auto* error = std::get_if<macro::ExpandedSourceError>(&result)) {
            status_->setText(destination + " — " + QString::fromStdString(error->message));
            return;
        }
    }
    status_->setText("Expansão exportada em " + root);
}

void ProgramFlowPanel::saveArtifact(const QString& suggestedName,
                                    const QString& filter,
                                    std::string_view data) {
    const auto path =
        QFileDialog::getSaveFileName(this, "Exportar artefato", suggestedName, filter);
    if (path.isEmpty())
        return;
    for (const auto& source : paths_) {
        if (source.startsWith(":/"))
            continue;
        std::error_code error;
        if (std::filesystem::equivalent(pathFor(source), pathFor(path), error)) {
            status_->setText("Escolha um destino diferente dos fontes da sessão.");
            return;
        }
    }
    QSaveFile output(path);
    const auto size = static_cast<qint64>(data.size());
    if (!output.open(QIODevice::WriteOnly) || output.write(data.data(), size) != size ||
        !output.commit()) {
        status_->setText("Falha na exportação — " + output.errorString());
        return;
    }
    status_->setText("Artefato exportado em " + path);
}
