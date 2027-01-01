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

#include "editpianosheetdialog.h"
#include "../core/config.h"
#include "../core/piano/piano.h"
#include "QScroller"
#include "displaysize.h"
#include "qtconfig.h"
#include "ui_editpianosheetdialog.h"
#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QKeyEvent>
#include <QScrollBar>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QMessageBox>
#include <algorithm>
#include <cmath>
#include <vector>
#include <QTimeZone>
#include <assert.h>

namespace
{
// Fit a line to log(B) with Huber weights. Compare one line with two
// independent lines over the same local window around each boundary.
double lineLoss(const std::vector<std::pair<double, double>>& points)
{
  double intercept = 0, slope = 0;
  std::vector<double> weights(points.size(), 1.0);
  for (int iteration = 0; iteration < 6; ++iteration) {
    double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = 0; i < points.size(); ++i) {
      const auto [x, y] = points[i];
      const double w = weights[i];
      sw += w; sx += w*x; sy += w*y; sxx += w*x*x; sxy += w*x*y;
    }
    const double denominator = sw*sxx - sx*sx;
    if (sw <= 0 || std::abs(denominator) < 1e-12) return 1e30;
    slope = (sw*sxy - sx*sy) / denominator;
    intercept = (sy - slope*sx) / sw;
    for (size_t i = 0; i < points.size(); ++i) {
      const double residual = std::abs(points[i].second - intercept - slope*points[i].first);
      weights[i] = residual > 0.15 ? 0.15 / residual : 1.0;
    }
  }
  double loss = 0;
  for (const auto& point : points) {
    const double r = std::abs(point.second - intercept - slope*point.first);
    loss += r <= 0.15 ? r*r : 0.30*r - 0.0225;
  }
  return loss;
}

// Compare all candidate bass boundaries on the same set of measurements.
// A quadratic baseline absorbs the gradual bend of log(B); a step and a
// change of slope describe a possible transition.
double bassTransitionLoss(const std::vector<std::pair<double, double>>& points,
                          int boundary)
{
  const int terms = boundary < 0 ? 3 : 5;
  std::vector<double> weights(points.size(), 1.0);
  std::vector<double> coefficients(terms, 0.0);
  auto basis = [boundary](double key) {
    const double x = key / 12.0;
    const double t = (key - boundary + 0.5) / 12.0;
    return std::vector<double>{1.0, x, x*x,
        key >= boundary ? 1.0 : 0.0, std::max(0.0, t)};
  };
  for (int iteration = 0; iteration < 8; ++iteration) {
    double matrix[5][6] = {};
    for (size_t i = 0; i < points.size(); ++i) {
      const auto v = basis(points[i].first);
      for (int r = 0; r < terms; ++r) {
        for (int c = 0; c < terms; ++c) matrix[r][c] += weights[i]*v[r]*v[c];
        matrix[r][terms] += weights[i]*v[r]*points[i].second;
      }
    }
    for (int col = 0; col < terms; ++col) {
      int pivot = col;
      for (int r = col + 1; r < terms; ++r)
        if (std::abs(matrix[r][col]) > std::abs(matrix[pivot][col])) pivot = r;
      if (std::abs(matrix[pivot][col]) < 1e-10) return 1e30;
      for (int c = col; c <= terms; ++c) std::swap(matrix[col][c], matrix[pivot][c]);
      const double scale = matrix[col][col];
      for (int c = col; c <= terms; ++c) matrix[col][c] /= scale;
      for (int r = 0; r < terms; ++r) if (r != col) {
        const double factor = matrix[r][col];
        for (int c = col; c <= terms; ++c) matrix[r][c] -= factor*matrix[col][c];
      }
    }
    for (int r = 0; r < terms; ++r) coefficients[r] = matrix[r][terms];
    for (size_t i = 0; i < points.size(); ++i) {
      const auto v = basis(points[i].first);
      double prediction = 0;
      for (int r = 0; r < terms; ++r) prediction += coefficients[r]*v[r];
      const double residual = std::abs(points[i].second - prediction);
      weights[i] = residual > 0.15 ? 0.15 / residual : 1.0;
    }
  }
  double loss = 0;
  for (const auto& point : points) {
    const auto v = basis(point.first);
    double prediction = 0;
    for (int r = 0; r < terms; ++r) prediction += coefficients[r]*v[r];
    const double residual = std::abs(point.second - prediction);
    loss += residual <= 0.15 ? residual*residual : 0.30*residual - 0.0225;
  }
  return loss;
}

int suggestSingleBassBreak(const Keyboard& keyboard)
{
  std::vector<std::pair<double, double>> points;
  const int end = std::min(24, keyboard.getNumberOfKeys());
  for (int i = 0; i < end; ++i) {
    const Key& key = keyboard[i];
    const double b = key.getMeasuredInharmonicity();
    if (b > 0 && b < 0.1 && key.getRecognitionQuality() >= 0.2)
      points.emplace_back(i, std::log(b));
  }
  if (points.size() < 10) return 0;
  const double baseline = bassTransitionLoss(points, -1);
  double bestLoss = baseline - 0.015;
  int best = 0;
  for (int k = 4; k <= std::min(20, end - 4); ++k) {
    const auto before = std::count_if(points.begin(), points.end(),
        [k](const auto& p) { return p.first < k; });
    if (before < 4 || static_cast<int>(points.size()) - before < 4) continue;
    const double loss = bassTransitionLoss(points, k);
    if (loss < bestLoss) { bestLoss = loss; best = k; }
  }
  return best;
}

int suggestBreak(const Keyboard& keyboard, int low, int high)
{
  int best = 0;
  double bestGain = 0.003;
  const int count = keyboard.getNumberOfKeys();
  for (int boundary = low; boundary <= high && boundary < count; ++boundary) {
    std::vector<std::pair<double, double>> left, right, all;
    for (int i = std::max(0, boundary - 8); i < std::min(count, boundary + 8); ++i) {
      const Key& key = keyboard[i];
      const double value = key.getMeasuredInharmonicity();
      if (!(value > 0 && value < 0.1) || key.getRecognitionQuality() < 0.2) continue;
      const auto point = std::make_pair(i - boundary + 0.5, std::log(value));
      all.push_back(point);
      (i < boundary ? left : right).push_back(point);
    }
    if (left.size() < 4 || right.size() < 4) continue;
    const double gain = (lineLoss(all) - lineLoss(left) - lineLoss(right)) / all.size();
    if (gain > bestGain) { bestGain = gain; best = boundary; }
  }
  return best;
}
}

EditPianoSheetDialog::EditPianoSheetDialog(const Piano &piano, QWidget *parent)
    : QDialog(parent, Qt::Window), ui(new Ui::EditPianoSheetDialog) {
  ui->setupUi(this);
  setModal(true);

  // if (DisplaySizeDefines::getSingleton()->isLEq(DS_XSMALL)) {
  //    // on small devices we need a bit more space for translated languages
  //    (e.g. German), reduce margins in general for xsmall devices
  //    layout()->setContentsMargins(3, 3, 3, 3);
  //    ui->scrollAreaWidgetContents->layout()->setContentsMargins(1, 1, 1, 1);
  // }

  ui->scrollArea->setFrameShape(QFrame::NoFrame);

  ui->nameLineEdit->setText(QString::fromStdWString(piano.getName()));
  ui->pianoType->setCurrentIndex(piano.getPianoType());
  ui->serialNumberLineEdit->setText(
      QString::fromStdWString(piano.getSerialNumber()));
  // we only need the year
  ui->yearEdit->setDate(
      QDate(QString::fromStdWString(piano.getManufactionYear()).toInt(), 1, 1));
  ui->productionLocationLineEdit->setText(
      QString::fromStdWString(piano.getManufactionLocation()));

  ui->tuningLocationLineEdit->setText(
      QString::fromStdWString(piano.getTuningLocation()));
  QDateTime time =
      QDateTime::fromString(QString::fromStdWString(piano.getTuningTime()),
                            "yyyy-MM-dd HH:mm:ss")
          .toLocalTime();
  time.setTimeZone(QTimeZone::UTC);
  ui->timeOfTuningDateTimeEdit->setDateTime(time.toLocalTime());

  ui->concertPitchSpinBox->setValue(piano.getConcertPitch());
  ui->numberOfKeysSpinBox->setValue(piano.getKeyboard().getNumberOfKeys());
  ui->keyNumberOfASpinBox->setValue(piano.getKeyboard().getKeyNumberOfA4() +
                                    1); // counting starts at 1 (not at 0)
  ui->keysOnBassBridgeSpinBox->setValue(
      piano.getKeyboard().getNumberOfBassKeys());
  const auto addBreakRow = [this](const QString& label) {
    auto* row = new QWidget(this);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* spin = new QSpinBox(row);
    spin->setRange(0, std::max(0, ui->numberOfKeysSpinBox->value() - 1));
    spin->setSpecialValueText(tr("Non défini"));
    spin->setToolTip(tr("Indice à partir de 0 de la première touche après la transition."));
    auto* detect = new QPushButton(tr("Détecter"), row);
    layout->addWidget(spin, 1);
    layout->addWidget(detect);
    return std::make_pair(row, spin);
  };
  auto first = addBreakRow(tr("Nombre de graves à corde filée simple"));
  auto treble = addBreakRow(tr("Touches avant le chevalet aigu"));
  mFirstBreak = first.second;
  mTrebleBreak = treble.second;
  mFirstBreak->setValue(piano.getKeyboard().getFirstCurvatureBreak());
  mTrebleBreak->setValue(piano.getKeyboard().getTrebleCurvatureBreak());
  auto* firstLabel = new QLabel(tr("Nombre de graves à corde filée simple"), this);
  auto* trebleLabel = new QLabel(tr("Touches avant le chevalet aigu"), this);
  const QString firstHelp = tr("Nombre de touches graves à une seule corde filée, avant les doubles basses filées. La valeur indique aussi l’indice (à partir de 0) de la première touche à cordes doubles.");
  const QString trebleHelp = tr("Nombre de touches avant la première touche du chevalet aigu. Cette valeur correspond à son indice à partir de 0. Non défini si la transition est inconnue.");
  for (auto* widget : {static_cast<QWidget*>(firstLabel), first.first, static_cast<QWidget*>(mFirstBreak)})
    widget->setToolTip(firstHelp);
  for (auto* widget : {static_cast<QWidget*>(trebleLabel), treble.first, static_cast<QWidget*>(mTrebleBreak)})
    widget->setToolTip(trebleHelp);
  ui->pianoManufacturerInformationLayout->insertRow(8, firstLabel, first.first);
  ui->pianoManufacturerInformationLayout->insertRow(9, trebleLabel, treble.first);
  auto* mainDetect = new QPushButton(tr("Détecter"), this);
  ui->horizontalLayout_5->addWidget(mainDetect);
  const Keyboard* keyboard = &piano.getKeyboard();
  const auto connectDetector = [this, keyboard](QPushButton* button, QSpinBox* field, int low, int high) {
    connect(button, &QPushButton::clicked, this, [this, keyboard, field, low, high]() {
      const int found = field == mFirstBreak ? suggestSingleBassBreak(*keyboard)
          : suggestBreak(*keyboard, low, high);
      if (found > 0 && found < ui->numberOfKeysSpinBox->value()) {
        field->setValue(found);
        field->setToolTip(tr("Suggestion fondée sur B mesuré. Vérifiez la position avant de valider."));
      } else {
        QMessageBox::information(this, tr("Détection"),
            tr("Les mesures disponibles ne donnent pas de transition suffisamment nette."));
      }
    });
  };
  connectDetector(mainDetect, ui->keysOnBassBridgeSpinBox, 12, 42);
  connectDetector(first.first->findChild<QPushButton*>(), mFirstBreak, 4, 20);
  connectDetector(treble.first->findChild<QPushButton*>(), mTrebleBreak, 45, 65);

  ui->scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  QScroller::grabGesture(ui->scrollArea->viewport(),
                         QScroller::LeftMouseButtonGesture);

  if (DisplaySizeDefines::getSingleton()->showMultiLineEditPianoDataSheet()) {
    ui->pianoManufacturerInformationLayout->setRowWrapPolicy(
        QFormLayout::WrapAllRows);
    ui->pianoOperatingSiteInformationLayout->setRowWrapPolicy(
        QFormLayout::WrapAllRows);
  } else {
    ui->pianoManufacturerInformationLayout->setRowWrapPolicy(
        QFormLayout::DontWrapRows);
    ui->pianoOperatingSiteInformationLayout->setRowWrapPolicy(
        QFormLayout::DontWrapRows);
  }

  ui->scrollAreaWidgetContents->installEventFilter(this);

  SHOW_DIALOG(this);
}

EditPianoSheetDialog::~EditPianoSheetDialog() { delete ui; }

void EditPianoSheetDialog::applyData(Piano *piano) const {
  assert(piano);

  piano->setName(ui->nameLineEdit->text().toStdWString());
  piano->setType(static_cast<piano::PianoType>(ui->pianoType->currentIndex()));
  piano->setSerialNumber(ui->serialNumberLineEdit->text().toStdWString());
  // we only need the year
  piano->setManufactureYear(
      QString("%1").arg(ui->yearEdit->date().year()).toStdWString());
  piano->setManufactureLocation(
      ui->productionLocationLineEdit->text().toStdWString());

  piano->setTuningLocation(ui->tuningLocationLineEdit->text().toStdWString());
  piano->setTuningTime(ui->timeOfTuningDateTimeEdit->dateTime()
                           .toUTC()
                           .toString("yyyy-MM-dd HH:mm:ss")
                           .toStdWString());
  piano->setConcertPitch(ui->concertPitchSpinBox->value());
  piano->getKeyboard().setNumberOfBassKeys(
      ui->keysOnBassBridgeSpinBox->value());
  piano->getKeyboard().setFirstCurvatureBreak(mFirstBreak->value());
  piano->getKeyboard().setTrebleCurvatureBreak(mTrebleBreak->value());

  piano->getKeyboard().changeKeyboardConfiguration(
      ui->numberOfKeysSpinBox->value(),
      ui->keyNumberOfASpinBox->value() - 1); // counting start from 1 to 0
}

void EditPianoSheetDialog::keyPressEvent(QKeyEvent *event) {
  switch (event->key()) {
  case Qt::Key_Return:
  case Qt::Key_Enter:
    if (!focusWidget() || focusWidget() == this ||
        focusWidget() == ui->scrollArea) {
      QDialog::keyPressEvent(event);
    }
    break;
  default:
    QDialog::keyPressEvent(event);
    break;
  }
}

bool EditPianoSheetDialog::eventFilter(QObject *o, QEvent *e) {
  if (o == ui->scrollAreaWidgetContents && e->type() == QEvent::Resize) {
    setMinimumWidth(
        ui->scrollAreaWidgetContents->minimumSizeHint().width() +
        ui->scrollArea->verticalScrollBar()->width() +
        ui->scrollAreaWidgetContents->layout()->contentsMargins().left() * 2);
  }

  return false;
}

void EditPianoSheetDialog::onSetTuningTimeToNow() {
  ui->timeOfTuningDateTimeEdit->setDateTime(QDateTime::currentDateTime());
}

void EditPianoSheetDialog::onNumberOfKeysChanged(int k) {
  ui->keyNumberOfASpinBox->setMaximum(k);
  if (mFirstBreak) mFirstBreak->setMaximum(std::max(0, k - 1));
  if (mTrebleBreak) mTrebleBreak->setMaximum(std::max(0, k - 1));
}

void EditPianoSheetDialog::onDefaultConcertPitch() {
  ui->concertPitchSpinBox->setValue(Piano::DEFAULT_CONCERT_PITCH);
}

void EditPianoSheetDialog::onDefaultNumberOfKeys() {
  ui->numberOfKeysSpinBox->setValue(Piano::DEFAULT_NUMBER_OF_KEYS);
}

void EditPianoSheetDialog::onDefaultKeyNumberOfA() {
  ui->keyNumberOfASpinBox->setValue(Piano::DEFAULT_KEY_NUMBER_OF_A + 1);
}

void EditPianoSheetDialog::onDefaultKeysOnBassBridge() {
  ui->keysOnBassBridgeSpinBox->setValue(Piano::DEFAULT_KEYS_ON_BASS_BRIDGE);
}
