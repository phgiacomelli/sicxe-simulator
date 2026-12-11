#include "FlowInspection.hpp"

#include <QAbstractTableModel>
#include <QComboBox>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>
#include <utility>

class FlowTableModel : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : count_;
    }
    int columnCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : headings_.size();
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
            return headings_.at(section);
        return QAbstractTableModel::headerData(section, orientation, role);
    }
    QVariant data(const QModelIndex& index, int role) const override {
        if (index.isValid() && (role == Qt::DisplayRole || role == Qt::ToolTipRole))
            return cell_(index.row(), index.column());
        return {};
    }

    void assign(QStringList headings, int count, std::function<QString(int, int)> cell) {
        beginResetModel();
        headings_ = std::move(headings);
        count_ = count;
        cell_ = std::move(cell);
        endResetModel();
    }

private:
    QStringList headings_;
    int count_{};
    std::function<QString(int, int)> cell_;
};

namespace {

QString text(std::string_view value) {
    return QString::fromUtf8(value.data(), value.size());
}

QString hex(std::uint64_t value, int width = 6) {
    return QString("%1").arg(value, width, 16, QLatin1Char('0')).toUpper();
}

QString signedHex(std::int64_t value) {
    return value < 0 ? "-" + hex(0U - static_cast<std::uint64_t>(value)) : hex(value);
}

QString bytes(std::span<const std::uint8_t> data) {
    QStringList result;
    for (const auto value : data)
        result.push_back(hex(value, 2));
    return result.join(' ');
}

using Lines = std::vector<std::string_view>;

Lines splitLines(std::string_view input) {
    Lines lines;
    while (!input.empty()) {
        const auto end = input.find_first_of("\r\n");
        lines.push_back(input.substr(0, end));
        if (end == std::string_view::npos)
            break;
        const bool crlf = input[end] == '\r' && input.substr(end).starts_with("\r\n");
        input.remove_prefix(end + (crlf ? 2 : 1));
    }
    return lines;
}

QString context(const Lines& lines, std::size_t selected) {
    if (selected == 0 || selected > lines.size())
        return {};
    QStringList result;
    const auto first = selected > 3 ? selected - 3 : 1;
    const auto last = std::min(selected + 3, lines.size());
    for (auto line = first; line <= last; ++line)
        result.push_back(QString("%1 %2  %3")
                             .arg(line == selected ? ">" : " ")
                             .arg(line, 4)
                             .arg(text(lines[line - 1])));
    return result.join('\n');
}

QString calls(const std::vector<macro::ExpansionFrame>& frames) {
    QStringList parts;
    for (const auto& call : frames)
        parts.push_back(QString("%1 (linha %2, definição %3)")
                            .arg(text(call.macroName))
                            .arg(call.invocation.line)
                            .arg(call.definition.line));
    return parts.join(" → ");
}

QString sourceOrigin(const macro::MacroSuccess& expansion, std::size_t line) {
    if (line == 0 || line > expansion.origins.size())
        return {};
    const auto& origin = expansion.origins[line - 1];
    if (origin.calls.empty())
        return QString::number(origin.source.line);
    return calls(origin.calls);
}

QString terms(const linker::LinkFieldChange& change) {
    QStringList parts;
    for (const auto& term : change.terms)
        parts.push_back(QString("%1%2 (%3)")
                            .arg(term.sign == linker::ModificationSign::Add ? "+" : "−",
                                 text(term.symbol),
                                 hex(term.globalOffset)));
    return parts.join(' ');
}

bool reserved(const assembler::ObjectLocatedLine& line) {
    return line.directive == assembler::ObjectDirectiveKind::Resb ||
           line.directive == assembler::ObjectDirectiveKind::Resw;
}

QString emitted(const linker::ObjectModule& module, std::uint32_t offset, std::size_t length) {
    QStringList result;
    const auto first = std::lower_bound(module.text.begin(),
                                        module.text.end(),
                                        offset,
                                        [](const linker::TextRecord& record, std::uint32_t start) {
                                            return record.offset + record.bytes.size() <= start;
                                        });
    for (auto record = first; record != module.text.end() && record->offset < offset + length;
         ++record) {
        const auto begin = std::max(offset, record->offset);
        const auto end = std::min(offset + length, record->offset + record->bytes.size());
        if (begin < end)
            result.push_back(
                bytes(std::span{record->bytes}.subspan(begin - record->offset, end - begin)));
    }
    return result.join(' ');
}

} // namespace

FlowInspection::FlowInspection(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    summary_ = new QLabel(this);
    summary_->setObjectName("flowInspectionSummary");
    summary_->setTextFormat(Qt::PlainText);
    summary_->setWordWrap(true);
    views_ = new QComboBox(this);
    views_->setObjectName("flowInspectionView");
    table_ = new QTableView(this);
    table_->setObjectName("flowInspectionTable");
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setAlternatingRowColors(true);
    table_->verticalHeader()->hide();
    auto* header = table_->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->setDefaultSectionSize(145);
    header->setStretchLastSection(true);
    model_ = new FlowTableModel(table_);
    table_->setModel(model_);

    comparison_ = new QWidget(this);
    auto* comparisons = new QHBoxLayout(comparison_);
    comparisons->setContentsMargins(0, 0, 0, 0);
    const auto addSide = [&](QLabel*& title, QPlainTextEdit*& editor) {
        auto* side = new QVBoxLayout;
        title = new QLabel(comparison_);
        title->setTextFormat(Qt::PlainText);
        editor = new QPlainTextEdit(comparison_);
        editor->setReadOnly(true);
        editor->setLineWrapMode(QPlainTextEdit::NoWrap);
        editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        editor->setMinimumHeight(74);
        side->addWidget(title);
        side->addWidget(editor);
        comparisons->addLayout(side, 1);
    };
    addSide(leftTitle_, left_);
    addSide(rightTitle_, right_);
    left_->setObjectName("flowDetailBefore");
    right_->setObjectName("flowDetailAfter");

    detailStatus_ = new QLabel(this);
    detailStatus_->setObjectName("flowDetailStatus");
    detailStatus_->setTextFormat(Qt::PlainText);
    detailStatus_->setWordWrap(true);
    detailStatus_->setMaximumHeight(48);
    previous_ = new QPushButton("Detalhe anterior", this);
    next_ = new QPushButton("Próximo detalhe", this);
    previous_->setObjectName("flowPreviousDetail");
    next_->setObjectName("flowNextDetail");
    auto* navigation = new QHBoxLayout;
    navigation->addWidget(detailStatus_, 1);
    navigation->addWidget(previous_);
    navigation->addWidget(next_);

    layout->addWidget(summary_);
    layout->addWidget(views_, 0, Qt::AlignLeft);
    layout->addWidget(table_, 2);
    layout->addWidget(comparison_, 1);
    layout->addLayout(navigation);
    connect(views_, &QComboBox::currentIndexChanged, this, &FlowInspection::renderView);
    connect(table_->selectionModel(),
            &QItemSelectionModel::currentRowChanged,
            this,
            [this](const QModelIndex& index) { updateDetail(index.row()); });
    connect(previous_, &QPushButton::clicked, this, [this] {
        selectDetail(table_->currentIndex().row() - 1);
    });
    connect(next_, &QPushButton::clicked, this, [this] {
        selectDetail(table_->currentIndex().row() + 1);
    });
    display(nullptr);
}

void FlowInspection::display(const flow::Session* session, std::optional<std::size_t> step) {
    session_ = session;
    step_ = step;
    QSignalBlocker block(views_);
    views_->clear();
    if (session_ && step_) {
        switch (session_->steps()[*step_].operation) {
            case flow::Operation::Expand:
                views_->addItems({"Linhas expandidas", "Definições e argumentos"});
                break;
            case flow::Operation::AssembleOne:
                views_->addItems({"Linhas e offsets", "Símbolos locais", "EXTDEF", "EXTREF"});
                break;
            case flow::Operation::AssembleTwo:
                views_->addItems({"Registros objeto", "Bytes e reservas"});
                break;
            case flow::Operation::LinkOne:
                views_->addItems({"Seções e faixas", "Símbolos globais"});
                break;
            case flow::Operation::LinkTwo:
                views_->addItems({"Campos corrigidos", "Texto ligado"});
                if (session_->combinedObject())
                    views_->addItem("Objeto combinado");
                else if (session_->absoluteImage())
                    views_->addItem("Imagem absoluta");
                break;
            case flow::Operation::PrepareLoad:
                views_->addItem("Bytes finais");
                if (session_->mode() == flow::Mode::Relocatable)
                    views_->addItem("Ajustes da carga");
                break;
        }
    }
    views_->setVisible(views_->count() > 1);
    renderView();
}

void FlowInspection::renderView() {
    rows({}, 0, {});
    if (!session_ || !step_) {
        summary_->setText(session_
                              ? "Execute a próxima etapa para gerar um resultado."
                              : "Adicione os fontes na ordem de ligação e inicie a preparação.");
        return;
    }
    const auto& step = session_->steps()[*step_];
    const auto view = views_->currentIndex();
    switch (step.operation) {
        case flow::Operation::Expand:
            expansion(session_->segments()[*step.segment], view);
            break;
        case flow::Operation::AssembleOne:
        case flow::Operation::AssembleTwo:
            assembly(session_->segments()[*step.segment],
                     step.operation == flow::Operation::AssembleTwo,
                     view);
            break;
        case flow::Operation::LinkOne:
            linkLayout(view);
            break;
        case flow::Operation::LinkTwo:
            linkOutput(view);
            break;
        case flow::Operation::PrepareLoad:
            loadOutput(view);
            break;
    }
}

void FlowInspection::rows(QStringList headings,
                          int count,
                          std::function<QString(int, int)> cell,
                          std::function<Comparison(int)> compare) {
    compare_ = std::move(compare);
    model_->assign(std::move(headings), count, std::move(cell));
    table_->setVisible(model_->columnCount() != 0);
    if (count > 0)
        selectDetail(0);
    else
        updateDetail(-1);
}

void FlowInspection::selectDetail(int row) {
    if (row >= 0 && row < model_->rowCount()) {
        const auto index = model_->index(row, 0);
        table_->setCurrentIndex(index);
        table_->scrollTo(index);
        updateDetail(row);
    }
}

void FlowInspection::updateDetail(int row) {
    const auto count = model_->rowCount();
    previous_->setEnabled(row > 0);
    next_->setEnabled(row >= 0 && row + 1 < count);
    auto status =
        row < 0 ? QString() : QString("Inspeção — detalhe %1 de %2").arg(row + 1).arg(count);
    QString note;
    const bool compare = row >= 0 && row < count && static_cast<bool>(compare_);
    comparison_->setVisible(compare);
    if (compare) {
        const auto pair = compare_(row);
        leftTitle_->setText(pair.leftTitle);
        left_->setPlainText(pair.left);
        rightTitle_->setText(pair.rightTitle);
        right_->setPlainText(pair.right);
        note = pair.note;
    }
    if (!note.isEmpty())
        status += '\n' + note;
    detailStatus_->setText(status);
    detailStatus_->setToolTip(note);
}

void FlowInspection::objectRows(const std::string& records) {
    auto lines = splitLines(records);
    const auto count = lines.size();
    rows({"Tipo", "Finalidade", "Registro objeto"},
         count,
         [lines = std::move(lines)](int row, int column) {
             const auto record = lines[row];
             if (column == 0)
                 return text(record.substr(0, 1));
             if (column == 2)
                 return text(record);
             switch (record.front()) {
                 case 'H':
                     return QString("Cabeçalho da seção");
                 case 'D':
                     return QString("Símbolos exportados");
                 case 'R':
                     return QString("Referências externas");
                 case 'T':
                     return QString("Bytes emitidos");
                 case 'M':
                     return QString("Ajuste pendente");
                 default:
                     return QString("Fim e entrada");
             }
         });
}

void FlowInspection::memoryRows(const ProgramInput& image) {
    const auto data = std::span{image.bytes};
    rows({"Offset no programa", "Endereço em memória", "Bytes finais"},
         (data.size() + 15) / 16,
         [data, load = image.loadAddress](int row, int column) {
             const auto offset = static_cast<std::size_t>(row) * 16;
             if (column == 0)
                 return hex(offset);
             if (column == 1)
                 return hex(load + offset);
             return bytes(data.subspan(offset, std::min<std::size_t>(16, data.size() - offset)));
         });
}

void FlowInspection::expansion(const flow::Segment& segment, int view) {
    const auto& result = *segment.expansion;
    summary_->setText(
        QString(
            "%1 linhas de saída. Selecione uma linha para ver a origem e as chamadas aninhadas.")
            .arg(result.origins.size()));
    auto original = std::make_shared<const Lines>(splitLines(segment.source.text));
    if (view == 0) {
        auto expanded = std::make_shared<const Lines>(splitLines(result.expandedText));
        rows(
            {"Linha expandida", "Tipo", "Origem", "Fonte expandida"},
            result.origins.size(),
            [&result, expanded](int row, int column) {
                const auto& origin = result.origins[row];
                switch (column) {
                    case 0:
                        return QString::number(origin.expandedLine);
                    case 1:
                        return origin.calls.empty() ? QString("Copiada") : QString("Gerada");
                    case 2:
                        return sourceOrigin(result, origin.expandedLine);
                    default:
                        return text(expanded->at(row));
                }
            },
            [&result, original, expanded](int row) {
                const auto& origin = result.origins[row];
                const auto source =
                    origin.calls.empty() ? origin.source : origin.calls.front().invocation;
                return Comparison{"Fonte original",
                                  context(*original, source.line),
                                  "Fonte expandida",
                                  context(*expanded, origin.expandedLine),
                                  calls(origin.calls)};
            });
        return;
    }
    const auto& events = segment.macroEvents;
    summary_->setText(events.empty()
                          ? "O fonte passou pela expansão sem definições nem chamadas de macro."
                          : "Eventos da expansão na ordem em que ocorreram.");
    rows(
        {"Evento", "Macro", "Linha", "Argumentos e chamadas"},
        events.size(),
        [&events](int row, int column) {
            const auto& event = events[row];
            switch (column) {
                case 0:
                    return event.kind == macro::MacroEventKind::Definition ? QString("Definição")
                                                                           : QString("Associação");
                case 1:
                    return text(event.name);
                case 2:
                    return QString::number(event.position.line);
                default: {
                    QStringList arguments;
                    for (const auto& [formal, value] : event.arguments)
                        arguments.push_back(text(formal) + " = " + text(value));
                    const auto chain = calls(event.calls);
                    if (!chain.isEmpty())
                        arguments.push_back(chain);
                    return arguments.join("   ");
                }
            }
        },
        [&events, original](int row) {
            const auto& event = events[row];
            const auto origin =
                event.calls.empty() ? event.position : event.calls.front().invocation;
            return Comparison{"Origem no fonte",
                              context(*original, origin.line),
                              "Definição ou chamada",
                              context(*original, event.position.line)};
        });
}

void FlowInspection::assembly(const flow::Segment& segment, bool secondPass, int view) {
    const auto& layout = *segment.layout;
    summary_->setText(
        QString("Seção %1 • %2 bytes. %3")
            .arg(text(layout.section.name))
            .arg(layout.programLength)
            .arg(secondPass ? "T contém bytes emitidos. M indica ajustes pendentes de ligação."
                            : "Os offsets são relativos ao início desta seção."));
    if (secondPass && view == 0) {
        objectRows(segment.objectRecords);
        return;
    }
    if (view == 0 || secondPass) {
        const auto& lines = layout.lines;
        const auto* module =
            secondPass ? &session_->modules()[*session_->steps()[*step_].segment] : nullptr;
        rows({"Linha expandida",
              "Offset da seção",
              "Tamanho",
              "Origem",
              secondPass ? "Bytes ou reserva" : "Fonte expandida"},
             lines.size(),
             [&lines, &segment, module](int row, int column) {
                 const auto& line = lines[row];
                 switch (column) {
                     case 0:
                         return QString::number(line.source().number);
                     case 1:
                         return hex(line.offset);
                     case 2:
                         return QString::number(line.sizeBytes());
                     case 3:
                         return sourceOrigin(*segment.expansion, line.source().number);
                     default:
                         if (!module)
                             return text(line.source().text);
                         if (reserved(line))
                             return QString("Reserva de %1 bytes").arg(line.sizeBytes());
                         return emitted(*module, line.offset, line.sizeBytes());
                 }
             });
        return;
    }
    if (view == 1) {
        rows({"Símbolo local", "Offset da seção", "Linha expandida"},
             layout.symbols.size(),
             [&layout](int row, int column) {
                 const auto& symbol = layout.symbols[row];
                 if (column == 0)
                     return text(symbol.name);
                 if (column == 1)
                     return hex(layout.toSectionOffset(symbol.address));
                 return QString::number(symbol.definition.line);
             });
    } else if (view == 2) {
        rows({"Exportação", "Offset da seção", "Linha expandida"},
             layout.exports.size(),
             [&layout](int row, int column) {
                 const auto& symbol = layout.exports[row];
                 if (column == 0)
                     return text(symbol.name);
                 if (column == 1)
                     return hex(symbol.offset);
                 return QString::number(symbol.declaration.line);
             });
    } else {
        rows({"Referência externa", "Linha expandida"},
             layout.externalReferences.size(),
             [&layout](int row, int column) {
                 const auto& symbol = layout.externalReferences[row];
                 return column == 0 ? text(symbol.name) : QString::number(symbol.declaration.line);
             });
    }
}

void FlowInspection::linkLayout(int view) {
    const auto& layout = *session_->layout();
    summary_->setText(QString("%1 seções • %2 bytes • Offset de entrada %3")
                          .arg(layout.sections.size())
                          .arg(layout.totalLength)
                          .arg(hex(layout.entryOffset)));
    if (view == 0) {
        rows({"Seção", "Offset no programa", "Fim exclusivo", "Tamanho (bytes)"},
             layout.sections.size(),
             [&layout](int row, int column) {
                 const auto& section = layout.sections[row];
                 switch (column) {
                     case 0:
                         return text(section.name);
                     case 1:
                         return hex(section.baseOffset);
                     case 2:
                         return hex(section.endOffset());
                     default:
                         return QString::number(section.length);
                 }
             });
    } else {
        rows({"Símbolo global", "Seção", "Offset da seção", "Offset no programa"},
             layout.symbols.size(),
             [&layout](int row, int column) {
                 const auto& symbol = layout.symbols[row];
                 switch (column) {
                     case 0:
                         return text(symbol.name);
                     case 1:
                         return text(symbol.sectionName);
                     case 2:
                         return hex(symbol.relativeOffset);
                     default:
                         return hex(symbol.globalOffset);
                 }
             });
    }
}

void FlowInspection::linkOutput(int view) {
    const auto& linked = *session_->linked()->intermediate;
    summary_->setText(
        QString(
            "%1 campos corrigidos. %2 ainda dependem da carga ou da validação do endereço final.")
            .arg(session_->linkChanges().size())
            .arg(linked.residuals.size()));
    if (view == 2) {
        if (const auto* object = session_->combinedObject()) {
            objectRows(object->records);
        } else if (const auto* image = session_->absoluteImage()) {
            summary_->setText(QString("Imagem absoluta pronta • carga %1 • PC inicial %2")
                                  .arg(hex(image->loadAddress), hex(image->initialPc)));
            memoryRows(*image);
        }
        return;
    }
    if (view == 1) {
        const auto& data = linked.text;
        rows({"Offset no programa", "Bytes ligados (— para reservas)"},
             (data.size() + 15) / 16,
             [&data](int row, int column) {
                 const auto offset = static_cast<std::size_t>(row) * 16;
                 if (column == 0)
                     return hex(offset);
                 QStringList result;
                 for (auto index = offset; index < std::min(offset + 16, data.size()); ++index)
                     result.push_back(data[index] ? hex(*data[index], 2) : QString("—"));
                 return result.join(' ');
             });
        return;
    }

    const auto& changes = session_->linkChanges();
    const auto& sections = session_->layout()->sections;
    rows(
        {"Seção", "Offset da seção", "Offset no programa", "Campo", "Termos resolvidos"},
        changes.size(),
        [&changes, &sections](int row, int column) {
            const auto& change = changes[row];
            switch (column) {
                case 0:
                    return text(sections[change.moduleIndex].name);
                case 1:
                    return hex(change.sectionOffset);
                case 2:
                    return hex(change.programOffset);
                case 3:
                    return QString("M%1").arg(change.halfBytes, 2, 10, QLatin1Char('0'));
                default:
                    return terms(change);
            }
        },
        [&changes](int row) {
            const auto& change = changes[row];
            return Comparison{
                "Antes da ligação",
                bytes(change.beforeBytes),
                "Após resolver os termos",
                QString("%1\n%2\nValor relativo %3\nCoeficiente da carga %4")
                    .arg(bytes(change.afterBytes), terms(change), signedHex(change.valueBeforeLoad))
                    .arg(change.loadAddressCoefficient)};
        });
}

void FlowInspection::loadOutput(int view) {
    const auto& image = *session_->program();
    const auto& linked = *session_->linked()->intermediate;
    const auto holes = std::count(linked.text.begin(), linked.text.end(), std::nullopt);
    const auto origin =
        session_->mode() == flow::Mode::Relocatable
            ? QString("PC inicial = carga + offset de entrada (%1)").arg(hex(linked.entryOffset))
            : QString("Carga e PC vieram da imagem absoluta do ligador");
    summary_->setText(
        QString("Carga %1 • PC inicial %2 • %3 bytes de reserva preenchidos com zero\n%4.")
            .arg(hex(image.loadAddress), hex(image.initialPc))
            .arg(holes)
            .arg(origin));
    if (view == 0) {
        memoryRows(image);
        return;
    }
    const auto& changes = session_->loadChanges();
    rows(
        {"Offset no programa", "Endereço em memória", "Campo", "Valor anterior", "Valor final"},
        changes.size(),
        [&changes](int row, int column) {
            const auto& change = changes[row];
            switch (column) {
                case 0:
                    return hex(change.programOffset);
                case 1:
                    return hex(change.memoryAddress);
                case 2:
                    return change.halfBytes == 5 ? QString("M05 (20 bits)")
                                                 : QString("M06 (24 bits)");
                case 3:
                    return hex(change.before);
                default:
                    return hex(change.after);
            }
        },
        [&changes, address = image.loadAddress](int row) {
            const auto& change = changes[row];
            auto expression = QString("%1 + (%2 × %3)")
                                  .arg(hex(change.before))
                                  .arg(change.coefficient)
                                  .arg(hex(address));
            if (change.halfBytes == 6)
                expression = "(" + expression + ") mod 2²⁴";
            return Comparison{"Antes de aplicar a carga",
                              bytes(change.beforeBytes),
                              "Depois de aplicar a carga",
                              QString("%1\n%2 = %3")
                                  .arg(bytes(change.afterBytes), expression, hex(change.after))};
        });
}
