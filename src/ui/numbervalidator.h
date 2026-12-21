#pragma once
// Whole numbers, whatever the keyboard: an Urdu, Arabic or Hindi keyboard types
// ۲۱, ٢١ or २१, and QML's own IntValidator refuses them (Clocks' time, a page
// number in Reader). They turn into 21 as they're typed. A number above top
// can't be typed at all.
#include <QIntValidator>
#include <QLocale>
#include <QtQml/qqmlregistration.h>

namespace zirah {

class NumberValidator : public QIntValidator
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit NumberValidator(QObject *parent = nullptr) : QIntValidator(parent) { setLocale(QLocale::c()); }

    State validate(QString &input, int &pos) const override
    {
        // (a validator may change what was typed: TextInput takes it over)
        for (QChar &c : input)
            if (const int digit = c.isDigit() ? c.digitValue() : -1; digit >= 0) c = QChar(char16_t(u'0' + digit));
        // Qt lets 29 through where 23 is the most ("not finished yet"), and Clocks
        // would take 29:00. More digits never make it smaller: the 9 isn't taken
        const State state = QIntValidator::validate(input, pos);
        bool number = false;
        const int value = input.toInt(&number);
        return state == Intermediate && number && value > 0 && value > top() ? Invalid : state;
    }
};

}   // namespace zirah
