#pragma once
// "Save a copy without it": the same file with its macros taken out, made in
// the sealed process and handed back on stdout (Zirah Office writes it).
// Office files lose their VBA project (.docm → .docx, .xlsm → .xlsx,
// .pptm → .pptx, the content types and relationships put right);
// OpenDocument files lose their Basic libraries, scripts and dialogs and
// every event that would start one. Everything else is copied as it is.
#include "model.h"

#include <QByteArray>

namespace office
{
/** The copy's bytes and its format ("docx" …); empty bytes if it can't be made. */
QByteArray stripMacros(const QByteArray &bytes, const Doc &doc, QString *format);
}
