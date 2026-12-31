/*****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
 *
 * This file is part of Entropy Piano Tuner.
 *
 * Entropy Piano Tuner is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * Entropy Piano Tuner is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * Entropy Piano Tuner. If not, see http://www.gnu.org/licenses/.
 *****************************************************************************/

#include "aboutdialog.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScroller>
#include <QTextBrowser>
#include <QThread>
#include <QVBoxLayout>

#include "core/system/eptexception.h"
#include "core/system/log.h"
#include "core/system/version.h"
#include "qtconfig.h"

AboutDialog::AboutDialog(QWidget *parent, QString iconPostfix)
    : QDialog(parent, Qt::Window) {
  EptAssert(parent, "Parent required for size");
  setModal(true);

  QRect r(parent->geometry());
  setGeometry(r.left() + r.width() / 4, r.top() + r.height() / 4, r.width() / 2,
              r.height() / 2);
  setWindowTitle(tr("About"));
  QVBoxLayout *mainLayout = new QVBoxLayout;
  mainLayout->setSpacing(0);
  setLayout(mainLayout);

  QHBoxLayout *titleLayout = new QHBoxLayout;
  mTitleBarLayout = titleLayout;
  mainLayout->addLayout(titleLayout);

  titleLayout->addWidget(
      new QLabel(QString("<h1>%1 %2</h1>")
                     .arg(tr("Entropy Piano Tuner"), EPT_VERSION_STRING)));
  titleLayout->addStretch();

  QString iconPath = ":/media/images/icon_256x256" + iconPostfix + ".png";
  QTextBrowser *text = new QTextBrowser;
  text->setStyleSheet("background-color: transparent;");
  text->setFrameShape(QFrame::NoFrame);
  text->setOpenLinks(false);
  QObject::connect(text, SIGNAL(anchorClicked(QUrl)), this,
                   SLOT(onOpenAboutUrl(QUrl)));
  mainLayout->addWidget(text);

  const bool french = QLocale().language() == QLocale::French;
  const auto localText = [french](const char *en, const char *fr) {
    return QString::fromUtf8(french ? fr : en);
  };
  const QString buildText =
      tr("Built on %1")
          .arg(QString::fromLatin1(__DATE__ " " __TIME__));

  QString dependenciesText = tr("Based on");
  dependenciesText.append(" <a href=\"Qt\">Qt</a>, <a "
                          "href=\"https://gitlab.com/tp3/qtmidi\">QtMidi</a>, "
                          "<a href=\"http://qwt.sf.net\">Qwt</a>, <a "
                          "href=\"http://fftw.org\">fftw3</a>");
#ifdef EPT_SHARED_ALGORITHMS
  dependenciesText.append(", <a href=\"http://libuv.org\">libuv</a>");
#endif
#if defined(Q_OS_IOS)
  dependenciesText.append(
      ", <a href=\"https://github.com/petegoodliffe/PGMidi\">PgMidi</a>");
#elif defined(Q_OS_ANDROID)
  dependenciesText.append(
      ", <a "
      "href=\"https://github.com/kshoji/USB-MIDI-Driver\">USB-Midi-Driver</a>");
#else
  dependenciesText.append(
      ", <a href=\"http://www.music.mcgill.ca/~gary/rtmidi\">RtMidi</a>");
#endif

  const QString copyrightText = localText(
      "Original project © 2016, Department of Theoretical Physics III, University of Würzburg.",
      "Projet original © 2016, Département de physique théorique III, Université de Würzburg.");
  const QString licenseText =
      tr("This software is licensed under the terms of the %1. The source code "
         "can be accessed at %2.")
          .arg(
              "<a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">GPLv3+</a>",
              "<a "
              "href=\"https://gitlab.com/tp3/Entropy-Piano-Tuner\">GitLab</a>");

  const QString warrantyText =
      tr("The program is provided AS IS with NO WARRANTY OF ANY KIND, "
         "INCLUDING THE WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A "
         "PARTICULAR PURPOSE.");

  const QString acknowledgementsText =
      tr("We thank all those who have contributed to the project:") +
      " Prof. Dr. S. R. Dahmen, A. Frick, A. Heilrath, M. Jiminez, Prof. Dr. "
      "W. Kinzel, M. Kohl, L. Kusmierz, Prof. Dr. A. C. Lehmann, B. Olbrich., "
      "Dr. J. Um, Zhou Ying, Xavier Monnin";

  auto makeParagraphTags = [](const QString &t) { return "<p>" + t + "</p>"; };
  QString completeText;
  completeText.append("<html><img src=\"" + iconPath +
                      "\" style=\"float: left;\"/>");

  completeText.append(makeParagraphTags(localText(
      "<b>Original project</b><br>Prof. Dr. Haye Hinrichsen and Christoph Wick M.Sc.",
      "<b>Projet original</b><br>Prof. Dr. Haye Hinrichsen et Christoph Wick M.Sc.")));
  completeText.append(makeParagraphTags(localText(
      "<b>Qt 6 fork and V2 development</b><br>Rodolphe Nesti — engine and interface modifications, recording diagnostics and tuning experiments.",
      "<b>Version dérivée Qt 6 et développement V2</b><br>Rodolphe Nesti — modifications du moteur et de l’interface, diagnostics d’enregistrement et essais d’accord.")));
  completeText.append(makeParagraphTags(buildText));
  completeText.append(makeParagraphTags(localText(
      "<b>Scientific background</b><br><a href=\"http://www.sbfisica.org.br/rbef/pdf/342301.pdf\">Original article on entropy-based piano tuning</a>",
      "<b>Référence scientifique</b><br><a href=\"http://www.sbfisica.org.br/rbef/pdf/342301.pdf\">Article original sur l’accord du piano par l’entropie</a>")));
  completeText.append(makeParagraphTags(dependenciesText));
  completeText.append(makeParagraphTags(copyrightText));
  completeText.append(makeParagraphTags(licenseText));
  completeText.append(makeParagraphTags(warrantyText));
  completeText.append(makeParagraphTags(acknowledgementsText));

  completeText.append("</html>");

  text->setHtml(completeText);

  QHBoxLayout *okButtonLayout = new QHBoxLayout;
  okButtonLayout->setContentsMargins(0, 0, 0, 0);
  mainLayout->addLayout(okButtonLayout);
  okButtonLayout->addStretch();

  QPushButton *okButton = new QPushButton(tr("Ok"));
  okButtonLayout->addWidget(okButton);

  QObject::connect(okButton, SIGNAL(clicked()), this, SLOT(accept()));

  QScroller::grabGesture(text);
  text->setReadOnly(true);
  text->setTextInteractionFlags(Qt::LinksAccessibleByMouse |
                                Qt::LinksAccessibleByKeyboard);

  SHOW_DIALOG(this);
}

void AboutDialog::onOpenAboutUrl(QUrl url) {
  if (url.toString() == "Qt") {
    QMessageBox::aboutQt(this);
  } else {
    QDesktopServices::openUrl(url);
  }
}

void AboutDialog::onOpenAboutLink(QString link) {
  QDesktopServices::openUrl(QUrl::fromUserInput(link));
}
