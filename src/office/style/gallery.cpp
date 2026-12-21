// zirah-style-gallery THEME DARK OUT.png: a dialog of Qt Widgets drawn in
// Zirah's style for one theme (pictures for the design check; not installed).
// It looks like the kind of dialog LibreOffice draws through Qt: tabs, a
// list, fields, boxes, buttons.
#include "zirahstyle.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    auto *style = new ZirahStyle(zirahLook(QString::fromUtf8(argv[1]), QByteArray(argv[2]) == "1"));
    QApplication::setStyle(style);
    QWidget w;
    w.setWindowTitle("Paragraph");
    w.resize(620, 430);
    auto *outer = new QVBoxLayout(&w);
    auto *tabs = new QTabWidget;
    outer->addWidget(tabs);
    auto *page = new QWidget;
    tabs->addTab(page, "Indents & Spacing");
    tabs->addTab(new QWidget, "Alignment");
    tabs->addTab(new QWidget, "Text Flow");
    tabs->addTab(new QWidget, "Borders");
    auto *row = new QHBoxLayout(page);
    auto *list = new QListWidget;
    for (const char *s : {"Default Paragraph Style", "Title", "Subtitle", "Heading 1", "Heading 2", "Text Body", "List Bullet", "Quotations"}) list->addItem(s);
    list->setCurrentRow(3);
    list->setMaximumWidth(200);
    row->addWidget(list);
    auto *right = new QVBoxLayout;
    row->addLayout(right);
    auto *indent = new QGroupBox("Indent");
    auto *form = new QFormLayout(indent);
    auto *before = new QSpinBox; before->setSuffix(" cm"); before->setValue(0);
    auto *after = new QSpinBox; after->setSuffix(" cm"); after->setValue(1);
    form->addRow("Before text:", before);
    form->addRow("After text:", after);
    auto *font = new QComboBox; font->addItems({"Carlito", "Caladea", "Liberation Sans"});
    form->addRow("Font:", font);
    auto *name = new QLineEdit("Harbour Festival 2027");
    form->addRow("Title:", name);
    right->addWidget(indent);
    auto *spacing = new QGroupBox("Line spacing");
    auto *sv = new QVBoxLayout(spacing);
    auto *single = new QRadioButton("Single"); single->setChecked(true);
    sv->addWidget(single);
    sv->addWidget(new QRadioButton("1.15 lines"));
    auto *keep = new QCheckBox("Keep with next paragraph"); keep->setChecked(true);
    sv->addWidget(keep);
    sv->addWidget(new QCheckBox("Don't add space between paragraphs of the same style"));
    auto *slider = new QSlider(Qt::Horizontal); slider->setValue(60);
    sv->addWidget(slider);
    auto *bar = new QProgressBar; bar->setValue(61);
    sv->addWidget(bar);
    right->addWidget(spacing);
    auto *buttons = new QDialogButtonBox;
    buttons->addButton("Help", QDialogButtonBox::HelpRole);
    buttons->addButton("Reset", QDialogButtonBox::ResetRole);
    buttons->addButton("Cancel", QDialogButtonBox::RejectRole);
    QPushButton *ok = buttons->addButton("OK", QDialogButtonBox::AcceptRole);
    ok->setDefault(true);
    outer->addWidget(buttons);
    w.show();
    app.processEvents();
    return w.grab().save(QString::fromUtf8(argv[3])) ? 0 : 1;
}
