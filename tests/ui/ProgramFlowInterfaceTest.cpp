#include "ui/ExecutionPanel.hpp"
#include "ui/FlowInspection.hpp"
#include "ui/MainWindow.hpp"
#include "ui/MemoryPanel.hpp"
#include "ui/RegisterPanel.hpp"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTest>

namespace {

QPushButton* button(const QWidget& widget, const char* name) {
    return widget.findChild<QPushButton*>(name);
}

void stepPreparation(QPushButton* next, const QListWidget& steps, int index) {
    QVERIFY(next->isEnabled());
    next->click();
    QTRY_VERIFY(steps.item(index)->text().startsWith("✓"));
}

QPushButton* stepButton(const MainWindow& window) {
    auto* panel = window.findChild<ExecutionPanel*>();
    for (auto* item : panel->findChildren<QPushButton*>()) {
        if (item->text() == "Executar Passo")
            return item;
    }
    return nullptr;
}

} // namespace

class ProgramFlowInterfaceTest : public QObject {
    Q_OBJECT

private slots:
    void inspectsTheExampleAndExecutesInTheSharedVm() {
        MainWindow window;
        window.show();
        auto* tabs = window.findChild<QTabWidget*>("simulatorTabs");
        QCOMPARE(tabs->tabText(0), QString("Fluxo do Programa"));
        QCOMPARE(tabs->tabText(1), QString("Máquina Virtual"));
        auto* flow = tabs->widget(0);
        auto* sources = flow->findChild<QListWidget*>("flowSources");
        auto* steps = flow->findChild<QListWidget*>("flowSteps");
        auto* address = flow->findChild<QLineEdit*>("flowLoadAddress");
        auto* start = button(*flow, "flowStart");
        auto* next = button(*flow, "flowNext");
        auto* load = button(*flow, "flowLoad");
        QVERIFY(!start->isEnabled());
        QVERIFY(!load->isVisible());
        button(*flow, "flowExample")->click();
        QCOMPARE(sources->count(), 2);
        start->click();
        QTRY_COMPARE(steps->count(), 9);
        for (int step = 0; step < 4; ++step)
            stepPreparation(next, *steps, step);

        steps->setCurrentRow(0);
        auto* table = flow->findChild<QTableView*>("flowInspectionTable");
        QVERIFY(table->model()->rowCount() > 0);
        button(*flow, "flowNextDetail")->click();
        QVERIFY(steps->item(4)->text().startsWith("·"));
        steps->setCurrentRow(3);
        auto* model = table->model();
        int generated = -1;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto origin = model->index(row, 2).data().toString();
            if (origin.contains("TWOVAL") && origin.contains("LOADN")) {
                generated = row;
                break;
            }
        }
        QVERIFY(generated >= 0);
        table->setCurrentIndex(model->index(generated, 0));
        auto* after = flow->findChild<QPlainTextEdit*>("flowDetailAfter");
        QVERIFY(after->toPlainText().simplified().contains("TWICE LDA #7"));
        const auto chain = flow->findChild<QLabel*>("flowDetailStatus")->text();
        QVERIFY(chain.contains("TWOVAL") && chain.contains("LOADN"));
        for (int step = 4; step < 8; ++step)
            stepPreparation(next, *steps, step);
        QVERIFY(sources->item(0)->text().contains("MAIN"));
        QVERIFY(sources->item(1)->text().contains("LIB"));
        address->setText("FFFFF");
        next->click();
        auto* diagnostic = flow->findChild<QLabel*>("flowDiagnostic");
        QTRY_VERIFY(diagnostic->isVisible());
        QVERIFY(!load->isVisible());
        address->setText("100");
        stepPreparation(next, *steps, 8);
        auto* views = flow->findChild<QComboBox*>("flowInspectionView");
        views->setCurrentText("Ajustes da carga");
        QCOMPARE(table->model()->index(0, 3).data().toString(), QString("000011"));
        QCOMPARE(table->model()->index(0, 4).data().toString(), QString("000111"));
        QVERIFY(flow->findChild<QLabel*>("flowPlacement")->text().contains("PC 000101"));
        QVERIFY(load->isVisible());
        load->click();
        QTRY_COMPARE(tabs->currentIndex(), 1);
        auto* execute = stepButton(window);
        QVERIFY(execute);
        for (int step = 0; step < 5; ++step)
            execute->click();
        auto* registers = window.findChild<RegisterPanel*>();
        auto* a = registers->findChildren<QLineEdit*>().front();
        QTRY_COMPARE(a->text(), QString("00000E"));
        auto* memory = window.findChild<MemoryPanel*>();
        memory->findChild<QLineEdit*>()->setText("10E");
        for (auto* item : memory->findChildren<QPushButton*>()) {
            if (item->text() == "Buscar")
                item->click();
        }
        auto* memoryTable = memory->findChild<QTableWidget*>();
        QCOMPARE(memoryTable->item(0, 2)->text(), QString("0E"));

        tabs->setCurrentIndex(0);
        button(*flow, "flowReset")->click();
        QCOMPARE(steps->count(), 0);
        sources->setCurrentRow(1);
        button(*flow, "flowRemoveSource")->click();
        start->click();
        QTRY_COMPARE(steps->count(), 6);
        for (int step = 0; step < 4; ++step)
            stepPreparation(next, *steps, step);
        next->click();
        QTRY_VERIFY(diagnostic->isVisible());
        QVERIFY(diagnostic->text().contains("TWICE"));
        QVERIFY(!next->isEnabled());
        QVERIFY(!load->isVisible());
        tabs->setCurrentIndex(1);
        QCOMPARE(a->text(), QString("00000E"));
    }

    void movingSourcesResetsPreparationAndChangesTheLinkedOrder() {
        MainWindow window;
        window.show();
        auto* flow = window.findChild<QTabWidget*>("simulatorTabs")->widget(0);
        auto* sources = flow->findChild<QListWidget*>("flowSources");
        auto* steps = flow->findChild<QListWidget*>("flowSteps");
        auto* start = button(*flow, "flowStart");
        auto* next = button(*flow, "flowNext");
        button(*flow, "flowExample")->click();
        start->click();
        QTRY_COMPARE(steps->count(), 9);
        stepPreparation(next, *steps, 0);
        button(*flow, "flowMoveSourceDown")->click();
        QCOMPARE(steps->count(), 0);
        QCOMPARE(sources->item(0)->text(), QString("twice.asm"));
        start->click();
        QTRY_COMPARE(steps->count(), 9);
        for (int step = 0; step < 7; ++step)
            stepPreparation(next, *steps, step);
        auto* table = flow->findChild<QTableView*>("flowInspectionTable");
        QCOMPARE(table->model()->index(0, 0).data().toString(), QString("LIB"));
        QCOMPARE(table->model()->index(0, 1).data().toString(), QString("000000"));
        QCOMPARE(table->model()->index(1, 0).data().toString(), QString("MAIN"));
        QCOMPARE(table->model()->index(1, 1).data().toString(), QString("000008"));
        auto* mode = flow->findChild<QComboBox*>("flowLinkMode");
        mode->setCurrentText("Absoluto");
        QCOMPARE(steps->count(), 0);
        QVERIFY(start->isEnabled());
        auto* address = flow->findChild<QLineEdit*>("flowLoadAddress");
        QVERIFY(address->isEnabled());
        address->setText("100");
        start->click();
        QTRY_COMPARE(steps->count(), 9);
        for (int step = 0; step < 9; ++step)
            stepPreparation(next, *steps, step);
        QVERIFY(!address->isEnabled());
        QVERIFY(flow->findChild<QLabel*>("flowPlacement")->text().contains("PC 000109"));
    }

    void explainsTheWrapOfA24BitRelocation() {
        flow::Session session({{"word.asm",
                                "MAIN    START 0\n"
                                "ENTRY   J ENTRY\n"
                                "DATA    WORD ENTRY-1\n"
                                "        END ENTRY\n",
                                {}}},
                              flow::Mode::Relocatable);
        while (session.completed() < session.steps().size()) {
            QVERIFY(session.advance(1));
        }
        FlowInspection inspection;
        inspection.display(&session, session.steps().size() - 1);
        auto* views = inspection.findChild<QComboBox*>("flowInspectionView");
        views->setCurrentText("Ajustes da carga");
        const auto* detail = inspection.findChild<QPlainTextEdit*>("flowDetailAfter");
        QVERIFY(detail->toPlainText().contains("(FFFFFF + (1 × 000001)) mod 2²⁴ = 000000"));
    }
};

QTEST_MAIN(ProgramFlowInterfaceTest)
#include "ProgramFlowInterfaceTest.moc"
