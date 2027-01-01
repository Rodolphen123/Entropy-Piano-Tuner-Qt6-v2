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

#include "pianofileioxml.h"
#include <QDebug>
#include <QTextStream>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <algorithm>
#include <locale>

#include "core/adapters/xmlfactory.h"
#include "core/analyzers/fftanalyzer.h"
#include "core/calculation/calculationmanager.h"
#include "core/system/eptexception.h"
#include "core/system/log.h"

namespace {
std::string preciseNumber(double value)
{
  std::ostringstream stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(17) << value;
  return stream.str();
}

std::string numberList(const std::vector<double>& values)
{
  std::ostringstream stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(17);
  for (size_t i = 0; i < values.size(); ++i)
    stream << (i ? " " : "") << values[i];
  return stream.str();
}
}

const QString PianoFileIOXml::FILE_TYPE_NAME("entropyPianoTunerFile");
const PianoFileIOXml::FileVersionType PianoFileIOXml::UNSET_FILE_VERSION(-1);
const PianoFileIOXml::FileVersionType PianoFileIOXml::CURRENT_FILE_VERSION(1);
const PianoFileIOXml::FileVersionType
    PianoFileIOXml::MIN_SUPPORTED_FILE_VERSION(1);

void PianoFileIOXml::write(QIODevice *device, const Piano &piano) const {
  EptAssert(device, "QIODevice may not be null");

  XmlWriterInterfacePtr writerPtr(XmlFactory::getDefaultWriter());
  XmlWriterInterface &writer(*writerPtr);

  writer.writeStartDocument();

  // root
  writer.writeStartElement(FILE_TYPE_NAME.toStdString());
  writer.writeAttribute("version", CURRENT_FILE_VERSION);

  // piano
  // ----------------------------------------------------------------------------------------
  writer.writeStartElement("piano");

  writer.writeAttribute("concertPitch", piano.getConcertPitch());
  writer.writeAttribute("type", piano.getPianoType());

  writer.writeTextElement("name", piano.getName());
  writer.writeTextElement("serialNumber", piano.getSerialNumber());
  writer.writeTextElement("manufactionYear", piano.getManufactionYear());
  writer.writeTextElement("manufactionLocation",
                          piano.getManufactionLocation());
  writer.writeTextElement("tuningLocation", piano.getTuningLocation());
  writer.writeTextElement("tuningTimestamp", piano.getTuningTime());

  // keyboard
  writer.writeStartElement("keyboard");
  const Keyboard &keyboard = piano.getKeyboard();

  writer.writeAttribute("numberOfKeys", keyboard.getNumberOfKeys());
  writer.writeAttribute("keyNumberOfA", keyboard.getKeyNumberOfA4());
  writer.writeAttribute("numberOfBassKeys", keyboard.getNumberOfBassKeys());
  writer.writeAttribute("firstCurvatureBreak", keyboard.getFirstCurvatureBreak());
  writer.writeAttribute("trebleCurvatureBreak", keyboard.getTrebleCurvatureBreak());

  for (size_t keyIndex = 0; keyIndex < keyboard.size(); ++keyIndex) {
    const Key &key = keyboard[keyIndex];
    writer.writeStartElement("key");

    writer.writeAttribute("key", static_cast<int>(keyIndex));
    writer.writeAttribute("recordedFrequency", key.getRecordedFrequency());
    writer.writeAttribute("measuredInharmonicity",
                          key.getMeasuredInharmonicity());
    writer.writeAttribute("computedFrequency", key.getComputedFrequency());
    writer.writeAttribute("tunedFrequency", key.getTunedFrequency());
    writer.writeAttribute("recorded", key.isRecorded());
    writer.writeAttribute("quality", key.getRecognitionQuality());

    // spectrum
    const Key::SpectrumType& spectrum(key.getSpectrum());
    writer.writeDoubleListElement("spectrum", spectrum);

    // peaks
    for (auto peak : key.getPeaks()) {
      writer.writeStartElement("peak");
      writer.writeAttribute("frequency", peak.first);
      writer.writeAttribute("intensity", peak.second);
      writer.writeEndElement(); // peak
    }

    const auto& highRes = key.getHighResPeaks();
    if (!highRes.candidates.empty()) {
      writer.writeStartElement("highrespeaks");
      writer.writeAttribute("version", highRes.version);
      writer.writeAttribute("extractorVersion", highRes.extractorVersion);
      writer.writeAttribute("samplingRateHz", highRes.samplingRateHz);
      writer.writeAttribute("analysisSamples", highRes.analysisSamples);
      writer.writeAttribute("fftSize", highRes.fftSize);
      writer.writeAttribute("window", highRes.window);
      writer.writeAttribute("zeroPaddingFactor", highRes.zeroPaddingFactor);
      writer.writeAttribute("f1SeedHz", highRes.f1SeedHz);
      writer.writeAttribute("bSeed", highRes.bSeed);
      for (const auto& candidate : highRes.candidates) {
        writer.writeStartElement("highrespeak");
        writer.writeAttribute("n", candidate.n);
        writer.writeAttribute("frequencyHz", candidate.frequencyHz);
        writer.writeAttribute("intensity", candidate.intensity);
        writer.writeAttribute("snrLinear", candidate.snrLinear);
        writer.writeAttribute("candidate", candidate.candidate);
        writer.writeEndElement(); // highrespeak
      }
      writer.writeEndElement(); // highrespeaks
    }

    writer.writeEndElement(); // key
  }

  writer.writeEndElement(); // keyboard

  // Keep the selected alternatives with the piano for later preview.
  if (!piano.getTuningCandidates().empty()) {
    writer.writeStartElement("tuningCandidates");
    writer.writeAttribute("selected", piano.getSelectedTuningCandidate());
    for (const auto& candidate : piano.getTuningCandidates()) {
      writer.writeStartElement("candidate");
      writer.writeAttribute("id", candidate.id);
      writer.writeAttribute("sourceCandidateId", candidate.sourceCandidateId);
      writer.writeAttribute("hMoteur", preciseNumber(candidate.hMoteur));
      writer.writeAttribute("hCommun", preciseNumber(candidate.hCommun));
      writer.writeAttribute("commonAvailable", candidate.commonEntropyAvailable);
      writer.writeAttribute("rBreak", preciseNumber(candidate.rBreak));
      writer.writeAttribute("objective", preciseNumber(candidate.objective));
      writer.writeAttribute("objectiveAvailable", candidate.objectiveAvailable);
      writer.writeAttribute("optimizationLambda", preciseNumber(candidate.optimizationLambda));
      writer.writeAttribute("selectionLambda", preciseNumber(candidate.selectionLambda));
      writer.writeAttribute("upperCutoffHz", preciseNumber(candidate.upperCutoffHz));
      writer.writeStartElement("pitches");
      writer.writeCharacters(numberList(candidate.pitches));
      writer.writeEndElement();
      writer.writeStartElement("scales");
      writer.writeCharacters(numberList(candidate.mollifierScales));
      writer.writeEndElement();
      writer.writeEndElement();
    }
    writer.writeEndElement();
  }

  // algorithm status
  // ----------------------------------------------------------------------------------------
  writer.writeStartElement("algorithms");

  const std::string &currentAlgorithm =
      CalculationManager::getSingleton().getCurrentAlgorithmId();
  const std::vector<SingleAlgorithmParametersPtr> &parameters =
      piano.getAlgorithmParameters().getParameters();

  if (currentAlgorithm.empty() == false) {
    writer.writeAttribute("current", currentAlgorithm);
  }

  for (const SingleAlgorithmParametersPtr ad : parameters) {
    writer.writeStartElement("algorithm");

    writer.writeAttribute("name", ad->getAlgorithmName());

    auto doubleParameters = ad->getDoubleParameters();
    for (const auto &dp : doubleParameters) {
      writer.writeStartElement("parameter");

      writer.writeAttribute("type", "double");

      writer.writeAttribute("name", dp.first);
      writer.writeCharacters(dp.second);

      writer.writeEndElement(); // parameter
    }

    auto intParameters = ad->getIntParameters();
    for (const auto &ip : intParameters) {
      writer.writeStartElement("parameter");

      writer.writeAttribute("type", "int");

      writer.writeAttribute("name", ip.first);
      writer.writeCharacters(ip.second);

      writer.writeEndElement(); // parameter
    }

    auto stringParameters = ad->getStringParameters();
    for (const auto &sp : stringParameters) {
      writer.writeStartElement("parameter");

      writer.writeAttribute("type", "string");

      writer.writeAttribute("name", sp.first);
      writer.writeCharacters(sp.second);

      writer.writeEndElement(); // parameter
    }

    writer.writeEndElement(); // algorithm
  }

  writer.writeEndElement(); // algorithm

  writer.writeEndElement(); // piano
  // finished

  writer.writeEndElement(); // entropyPianoTunerFile

  writer.writeEndDocument();

  if (writer.hasError()) {
    EPT_EXCEPT(EptException::ERR_CANNOT_WRITE_TO_FILE,
               "An error occured when writing to an xml stream.")
  }

  // write content as UTF-8
  std::wstring content = writer.close();
  QTextStream stream(device);
  stream << QString::fromStdWString(content);
  stream.flush();

  LogI("Successfully written xml to QIODevice");
}

void PianoFileIOXml::read(QIODevice *device, Piano &piano) {
  EptAssert(device, "QIODevice may not be null");

  auto startTime = std::chrono::high_resolution_clock::now();

  // preparation
  mFileVersion = UNSET_FILE_VERSION;
  piano.clearTuningCandidates();

  // create reader
  XmlReaderInterfacePtr readerPtr = XmlFactory::getDefaultReader();
  XmlReaderInterface &reader(*readerPtr);

  // read all as UTF-8
  QTextStream stream(device);
  reader.openString(stream.readAll().toStdWString());

  while (!reader.atEnd()) {
    // read only start elements
    if (!reader.readNextStartElement()) {
      break;
    }

    if (reader.name() == FILE_TYPE_NAME.toStdString()) {
      // read header information

      mFileVersion = reader.queryIntAttribute("version", UNSET_FILE_VERSION);

      if (mFileVersion == UNSET_FILE_VERSION) {
        LogW("No file version specified. Trying to continue with minimum "
             "supported.");
        mFileVersion = MIN_SUPPORTED_FILE_VERSION;
      }
      // check version
      if (mFileVersion < MIN_SUPPORTED_FILE_VERSION) {
        std::stringstream errormsg;
        errormsg << "File version " << mFileVersion
                 << " is not supported anymore. Minimum file version is "
                 << MIN_SUPPORTED_FILE_VERSION;
        EPT_EXCEPT(EptException::ERR_CANNOT_READ_FROM_FILE, errormsg.str());
      }
    } else if (reader.name() == "piano") {
      // read piano
      int type = reader.queryIntAttribute("type", piano.getPianoType());
      piano.setType(static_cast<piano::PianoType>(type));

      reader.queryRealAttributeRef("concertPitch", piano.getConcertPitch());

      while (!reader.atEnd()) {
        reader.readNext();

        // break on piano end
        if (reader.isEndElement() && reader.name() == "piano") {
          break;
        }

        // read start elements only
        if (reader.isStartElement() == false) {
          continue;
        }

        if (reader.name() == "name") {
          piano.setName(reader.queryWStringText());
        } else if (reader.name() == "serialNumber") {
          piano.setSerialNumber(reader.queryWStringText());
        } else if (reader.name() == "manufactionYear") {
          piano.setManufactureYear(reader.queryWStringText());
        } else if (reader.name() == "manufactionLocation") {
          piano.setManufactureLocation(reader.queryWStringText());
        } else if (reader.name() == "tuningLocation") {
          piano.setTuningLocation(reader.queryWStringText());
        } else if (reader.name() == "tuningTimestamp") {
          std::wstring text = reader.queryWStringText();
          if (text.size() > 0) {
            piano.setTuningTime(text);
          } else {
            piano.setTuningTimeToCurrentTime();
          }
        } else if (reader.name() == "tuningCandidates") {
          const std::string selected = reader.queryStringAttribute("selected", std::string());
          std::vector<TuningCandidateSummary> candidates;
          while (!reader.atEnd()) {
            reader.readNext();
            if (reader.isEndElement() && reader.name() == "tuningCandidates") break;
            if (!reader.isStartElement() || reader.name() != "candidate") continue;
            TuningCandidateSummary candidate;
            candidate.id = reader.queryStringAttribute("id", std::string());
            candidate.sourceCandidateId = reader.queryStringAttribute("sourceCandidateId", std::string());
            candidate.hMoteur = reader.queryRealAttribute("hMoteur", 0.0);
            candidate.hCommun = reader.queryRealAttribute("hCommun", 0.0);
            candidate.commonEntropyAvailable = reader.queryBoolAttribute("commonAvailable", false);
            candidate.rBreak = reader.queryRealAttribute("rBreak", 0.0);
            candidate.objective = reader.queryRealAttribute("objective", 0.0);
            candidate.objectiveAvailable = reader.queryBoolAttribute("objectiveAvailable", true);
            candidate.optimizationLambda = reader.queryRealAttribute("optimizationLambda", 0.0);
            candidate.selectionLambda = reader.queryRealAttribute("selectionLambda", 0.0);
            candidate.upperCutoffHz = reader.queryRealAttribute("upperCutoffHz", 0.0);
            while (!reader.atEnd()) {
              reader.readNext();
              if (reader.isEndElement() && reader.name() == "candidate") break;
              if (!reader.isStartElement()) continue;
              if (reader.name() == "pitches") candidate.pitches = reader.queryDoubleVectorText();
              else if (reader.name() == "scales") candidate.mollifierScales = reader.queryDoubleVectorText();
            }
            const auto finite = [](double x) { return std::isfinite(x); };
            if (!candidate.id.empty()
                && candidate.pitches.size() == static_cast<size_t>(piano.getKeyboard().getNumberOfKeys())
                && std::all_of(candidate.pitches.begin(), candidate.pitches.end(), finite)
                && std::all_of(candidate.mollifierScales.begin(), candidate.mollifierScales.end(), finite)
                && finite(candidate.hMoteur) && finite(candidate.hCommun) && finite(candidate.rBreak)
                && finite(candidate.objective) && finite(candidate.optimizationLambda)
                && finite(candidate.selectionLambda) && finite(candidate.upperCutoffHz))
              candidates.push_back(std::move(candidate));
          }
          if (!candidates.empty()) {
            const bool found = std::any_of(candidates.begin(), candidates.end(),
                [&](const auto& c) { return c.id == selected; });
            piano.setTuningCandidates(candidates, found ? selected : candidates.front().id);
          }
        } else if (reader.name() == "keyboard") {
          Keyboard &keyboard = piano.getKeyboard();
          // read keyboard data
          int numberOfKeys = reader.queryIntAttribute(
              "numberOfKeys", keyboard.getNumberOfKeys());
          int keyNumberOfA = reader.queryIntAttribute(
              "keyNumberOfA", keyboard.getKeyNumberOfA4());
          int numberOfBassKeys = reader.queryIntAttribute(
              "numberOfBassKeys", keyboard.getNumberOfBassKeys());
          keyboard.changeKeyboardConfiguration(numberOfKeys, keyNumberOfA);
          keyboard.setNumberOfBassKeys(numberOfBassKeys);
          keyboard.setFirstCurvatureBreak(reader.queryIntAttribute("firstCurvatureBreak", 12));
          keyboard.setTrebleCurvatureBreak(reader.queryIntAttribute("trebleCurvatureBreak", 0));

          while (!reader.atEnd()) {
            reader.readNext();

            // break if end element of keyboard element
            if (reader.isEndElement() && reader.name() == "keyboard") {
              break;
            }

            // read only start elements
            if (!reader.isStartElement()) {
              continue;
            }

            int keyIndex = reader.queryIntAttribute("key", -1);
            if (keyIndex < -1 || keyIndex > numberOfKeys - 1) {
              LogW("Invalid key index of %i", keyIndex);
              continue;
            }

            Key &key = keyboard[keyIndex];
            // Ne pas réutiliser un ancien cache persistant : le spectre moteur
            // est recalculé en mémoire à chaque lancement.
            key.getSpectrumCalculate().clear();
            key.setSpectrumCalculateSignature("");

            // clear the peaks list
            key.getPeaks().clear();
            key.clearHighResPeaks();

            // reset the specturum
            std::fill(key.getSpectrum().begin(), key.getSpectrum().end(), 0);

            // read data
            reader.queryRealAttributeRef("recordedFrequency",
                                         key.getRecordedFrequency());
            reader.queryRealAttributeRef("measuredInharmonicity",
                                         key.getMeasuredInharmonicity());
            reader.queryRealAttributeRef("computedFrequency",
                                         key.getComputedFrequency());
            reader.queryRealAttributeRef("tunedFrequency",
                                         key.getTunedFrequency());
            reader.queryBoolAttributeRef("recorded", key.isRecorded());
            reader.queryRealAttributeRef("quality",
                                         key.getRecognitionQuality());

            while (!reader.atEnd()) {
              reader.readNext();

              if (reader.isEndElement() && reader.name() == "key") {
                break;
              }

              if (reader.isStartElement() == false) {
                continue;
              }

              if (reader.name() == "spectrum") {
                  // spectrum
                  auto& spectrum = key.getSpectrum();

                  std::vector<double> readSpectrum =
                      reader.queryDoubleVectorText();

                  if (spectrum.size() != readSpectrum.size()) {
                      LogW("Spectrum sizes do not match");
                  }

                  spectrum = readSpectrum;
              }
              else if (reader.name() == "peak") {
                  qreal frequency = reader.queryRealAttribute("frequency", -1);
                  qreal intensity = reader.queryRealAttribute("intensity", -1);
                  key.getPeaks()[frequency] = intensity;
              }
              else if (reader.name() == "highrespeaks") {
                  auto& highRes = key.getHighResPeaks();
                  highRes.version = reader.queryIntAttribute("version", 0);
                  highRes.extractorVersion = reader.queryIntAttribute("extractorVersion", 0);
                  highRes.samplingRateHz = reader.queryRealAttribute("samplingRateHz", 0.0);
                  highRes.analysisSamples = reader.queryIntAttribute("analysisSamples", 0);
                  highRes.fftSize = reader.queryIntAttribute("fftSize", 0);
                  highRes.window = reader.queryStringAttribute("window", std::string());
                  highRes.zeroPaddingFactor = reader.queryIntAttribute("zeroPaddingFactor", 0);
                  highRes.f1SeedHz = reader.queryRealAttribute("f1SeedHz", 0.0);
                  highRes.bSeed = reader.queryRealAttribute("bSeed", 0.0);

                  while (!reader.atEnd()) {
                    reader.readNext();
                    if (reader.isEndElement() && reader.name() == "highrespeaks")
                      break;
                    if (!reader.isStartElement() || reader.name() != "highrespeak")
                      continue;

                    Key::HighResPeakCandidate candidate;
                    candidate.n = reader.queryIntAttribute("n", 0);
                    candidate.frequencyHz = reader.queryRealAttribute("frequencyHz", 0.0);
                    candidate.intensity = reader.queryRealAttribute("intensity", 0.0);
                    candidate.snrLinear = reader.queryRealAttribute("snrLinear", 0.0);
                    candidate.candidate = reader.queryIntAttribute("candidate", 0);
                    highRes.candidates.push_back(candidate);
                  }
              }
              else {
                  // QXmlStreamReader ignore les éléments inconnus : on ne loggue
                  // plus "Invalid child xml element" pour rester compatible.
                  // LogW("Invalid child xml element '%s'", reader.name().c_str());
              }
            }
            if (!key.getHighResPeaks().candidates.empty()) {
              key.setHighResInharmonicityEstimate(
                  FFTAnalyzer::estimateHighResInharmonicity(key.getHighResPeaks()));
              const auto& estimate = key.getHighResInharmonicityEstimate();
              LogV("HighResB loaded key=%d: identifiable=%d f1=%.6f B=%.8g C=%.4f K=%d",
                  keyIndex, estimate.identifiable ? 1 : 0, estimate.f1Hz,
                  estimate.B, estimate.confidence, estimate.validPartials);
              LogV("HighResB loaded cross-check key=%d: B_legacy=%.8g B_spectral=%.8g deltaB=%.8g",
                  keyIndex, key.getMeasuredInharmonicity(), estimate.B,
                  estimate.B - key.getMeasuredInharmonicity());
            }
          }
        } else if (reader.name() == "algorithms") {
          if (reader.hasAttribute("current")) {
            CalculationManager::getSingleton()
                .setCurrentAlgorithmInformationById(
                    reader.queryStringAttribute("current"));
          }

          // read single algorithms
          while (!reader.atEnd()) {
            reader.readNext();

            // break on algorithms end
            if (reader.isEndElement() && reader.name() == "algorithms") {
              break;
            }

            // read start elements only
            if (reader.isStartElement() == false) {
              continue;
            }

            if (reader.name() == "algorithm") {
              // algorithm name
              std::string algorithmName = reader.queryStringAttribute("name");

              SingleAlgorithmParametersPtr ad =
                  piano.getAlgorithmParameters().getOrCreate(algorithmName);

              // read a single algorithm
              while (!reader.atEnd()) {
                reader.readNext();

                // break on algorithm end
                if (reader.isEndElement() && reader.name() == "algorithm") {
                  break;
                }

                // read start elements only
                if (reader.isStartElement() == false) {
                  continue;
                }

                if (reader.name() == "parameter") {
                  std::string type = reader.queryStringAttribute("type");
                  std::string id = reader.queryStringAttribute("name");

                  if (type == "double") {
                    ad->setDoubleParameter(id, reader.queryDoubleText());
                  } else if (type == "int") {
                    ad->setIntParameter(id, reader.queryIntText());
                  } else if (type == "string") {
                    ad->setStringParameter(id, reader.queryStringText());
                  } else {
                    LogW("Unknown parameter type '%s' with id '%s'",
                         type.c_str(), id.c_str());
                  }

                } else {
                  LogW("Unknown start element: %s", reader.name().c_str());
                }
              }
            } else {
              LogW("Unknown start element: %s", reader.name().c_str());
            }
          }
        } else {
          LogW("Unknown start element: %s", reader.name().c_str());
        }
      }
    }
  }

  if (reader.hasError()) {
    EPT_EXCEPT(EptException::ERR_CANNOT_WRITE_TO_FILE,
               "An error occured when writing to an xml stream.")
  }

  // timing
  auto contentParseTime = std::chrono::high_resolution_clock::now();
  int contentTime =
      static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                           contentParseTime - startTime)
                           .count());

  LogI("XML file read. Content parsed in %i ms.", contentTime);
}
