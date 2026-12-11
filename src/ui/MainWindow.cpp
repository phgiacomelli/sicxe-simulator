#include "MainWindow.hpp"

#include "ExecutionPanel.hpp"
#include "FaultPanel.hpp"
#include "InputFaultText.hpp"
#include "MemoryPanel.hpp"
#include "ProgramFlowPanel.hpp"
#include "ProgramLoadDialog.hpp"
#include "RegisterPanel.hpp"

#include <QDockWidget>
#include <QMessageBox>
#include <QTabWidget>
#include <utility>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("SIC/XE Simulator");
    resize(1200, 800);
    controller_ = new MachineController(this);
    setupUi();
}

void MainWindow::setupUi() {
    tabs_ = new QTabWidget(this);
    tabs_->setObjectName("simulatorTabs");
    flowPanel_ = new ProgramFlowPanel(tabs_);
    auto* vmTab = new QMainWindow(tabs_);
    vmTab->setWindowFlags(Qt::Widget);
    tabs_->addTab(flowPanel_, "Fluxo do Programa");
    tabs_->addTab(vmTab, "Máquina Virtual");
    setCentralWidget(tabs_);

    executionPanel_ = new ExecutionPanel(vmTab);
    registerPanel_ = new RegisterPanel(vmTab);
    memoryPanel_ = new MemoryPanel(vmTab);
    faultPanel_ = new FaultPanel(vmTab);

    vmTab->setCentralWidget(memoryPanel_);

    auto* execDock = new QDockWidget("Controle de Execucao", vmTab);
    execDock->setWidget(executionPanel_);
    execDock->setAllowedAreas(Qt::TopDockWidgetArea | Qt::BottomDockWidgetArea);
    vmTab->addDockWidget(Qt::TopDockWidgetArea, execDock);

    auto* regDock = new QDockWidget("Registradores", vmTab);
    regDock->setWidget(registerPanel_);
    regDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    vmTab->addDockWidget(Qt::RightDockWidgetArea, regDock);

    auto* faultDock = new QDockWidget("Diagnostico e Falhas", vmTab);
    faultDock->setWidget(faultPanel_);
    faultDock->setAllowedAreas(Qt::BottomDockWidgetArea);
    vmTab->addDockWidget(Qt::BottomDockWidgetArea, faultDock);

    connect(flowPanel_, &ProgramFlowPanel::loadRequested, this, [this](ProgramInput program) {
        flowLoadPending_ = true;
        tabs_->setTabEnabled(1, false);
        controller_->loadProgram(std::move(program));
    });

    connect(executionPanel_, &ExecutionPanel::loadRequested, this, [this] {
        if (flowLoadPending_)
            return;
        auto* dialog = new ProgramLoadDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::ApplicationModal);
        connect(
            dialog, &ProgramLoadDialog::programReady, controller_, &MachineController::loadProgram);
        connect(controller_,
                &MachineController::loadFinished,
                dialog,
                &ProgramLoadDialog::handleLoadResult);
        dialog->open();
    });

    connect(controller_, &MachineController::inputRejected, this, [this](InputFault fault) {
        QMessageBox::critical(this, "Erro de Carga", inputFaultMessage(fault));
    });

    connect(executionPanel_, &ExecutionPanel::stepRequested, controller_, &MachineController::step);
    connect(executionPanel_, &ExecutionPanel::runRequested, controller_, &MachineController::run);
    connect(
        executionPanel_, &ExecutionPanel::pauseRequested, controller_, &MachineController::pause);
    connect(
        executionPanel_, &ExecutionPanel::resetRequested, controller_, &MachineController::reset);

    connect(controller_, &MachineController::runningChanged, this, [this](bool running) {
        running_ = running;
        updateExecutionState();
    });

    connect(controller_,
            &MachineController::snapshotChanged,
            this,
            [this](ImmutableMachineSnapshot snapshot) {
                registerPanel_->updateRegisters(snapshot->registers, highlightNextSnapshot_);
                memoryPanel_->updateMemory(snapshot->memory, changedMemory_);
                faultPanel_->updateFault(snapshot->lastFault);
                if (loaded_)
                    executionPanel_->showCurrentInstruction(snapshot->currentInstruction);
                highlightNextSnapshot_ = false;
                changedMemory_.clear();
            });

    connect(controller_, &MachineController::stepFinished, this, [this](const StepResult& result) {
        executionPanel_->updateInstruction(result);
        faulted_ = std::holds_alternative<MachineFault>(result);
        highlightNextSnapshot_ = true;
        changedMemory_.clear();
        if (const auto* success = std::get_if<StepSuccess>(&result)) {
            if (success->effect.memoryWrite) {
                if (const auto* byte = std::get_if<ByteWrite>(&*success->effect.memoryWrite)) {
                    changedMemory_.push_back(byte->address);
                } else {
                    const auto& word = std::get<WordWrite>(*success->effect.memoryWrite);
                    changedMemory_ = {word.address, word.address + 1, word.address + 2};
                }
            }
        }
        updateExecutionState();
    });

    connect(controller_, &MachineController::resetFinished, this, [this] {
        loaded_ = false;
        faulted_ = false;
        highlightNextSnapshot_ = false;
        changedMemory_.clear();
        executionPanel_->clearInstruction();
        updateExecutionState();
    });
    connect(controller_, &MachineController::loadFinished, this, [this](const LoadResult& result) {
        if (flowLoadPending_) {
            flowLoadPending_ = false;
            flowPanel_->handleLoadResult(result);
            tabs_->setTabEnabled(1, true);
            if (std::holds_alternative<LoadSuccess>(result))
                tabs_->setCurrentIndex(1);
        }
        if (std::holds_alternative<LoadSuccess>(result)) {
            loaded_ = true;
            faulted_ = false;
            highlightNextSnapshot_ = false;
            changedMemory_.clear();
            executionPanel_->clearInstruction();
            updateExecutionState();
        }
    });
    controller_->requestSnapshot();
}

void MainWindow::updateExecutionState() {
    executionPanel_->setExecutionState(loaded_, running_, faulted_);
}
