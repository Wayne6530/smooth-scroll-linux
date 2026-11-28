// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "service_page.h"

#include <QApplication>
#include <QGroupBox>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QTextStream>

using namespace SmoothScrollSettings;

namespace
{

int failures = 0;

void check(bool condition, const char* message)
{
  if (!condition)
  {
    QTextStream(stderr) << "FAIL: " << message << '\n';
    ++failures;
  }
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication application(argc, argv);

  ServicePage page;
  auto* box = page.findChild<QGroupBox*>(QStringLiteral("serviceLogBox"));
  auto* view = page.findChild<QPlainTextEdit*>(QStringLiteral("serviceLog"));
  check(box != nullptr, "the log box exists");
  check(view != nullptr, "the log view exists");
  check(box && box->isHidden(), "the log starts hidden");
  check(view && view->isReadOnly(), "the log is read-only");
  check(view && view->maximumBlockCount() == 400, "the log keeps a bounded number of blocks");

  if (!box)
    return failures == 0 ? 0 : 1;

  page.resize(594, 294);
  QResizeEvent small(QSize(594, 294), QSize(594, 446));
  QCoreApplication::sendEvent(&page, &small);
  check(box->isHidden(), "the log hides when the page is too small");

  page.resize(594, 322);
  QResizeEvent large(QSize(594, 322), QSize(594, 294));
  QCoreApplication::sendEvent(&page, &large);
  check(!box->isHidden(), "the log appears when the page has room");

  page.resize(594, 294);
  QResizeEvent smallAgain(QSize(594, 294), QSize(594, 322));
  QCoreApplication::sendEvent(&page, &smallAgain);
  check(box->isHidden(), "the log hides again when the page shrinks");

  if (failures == 0)
    QTextStream(stdout) << "service_page_test: OK\n";
  return failures == 0 ? 0 : 1;
}
