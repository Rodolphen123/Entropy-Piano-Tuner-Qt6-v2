#include "audiointerfaceforqt.h"
#include "core/audio/recorder/audiorecorder.h"

#include <QMediaDevices>
#include <QSettings>

#include "core/audio/pcmdevice.h"

const int AudioInterfaceForQt::DEFAULT_BUFFER_SIZE_MS(100);

AudioInterfaceForQt::AudioInterfaceForQt(AudioMode mode, QObject *parent)
    : QObject(parent), mMode(mode),
      mSettingsPrefix(mode == AudioMode::Input ? "audio/input/"
                                               : "audio/output/"),
      mPCMDevice(this) {
  // these settings are fixed
  // mFormat.setCodec("audio/pcm"); // Default in Qt 6
  mFormat.setSampleFormat(QAudioFormat::Int16);

  // default values, these can be changed
  mFormat.setSampleRate(mode == AudioMode::Input ? 44100 : 22050);
  mFormat.setChannelCount(mode == AudioMode::Input ? 1 : 2);
}

void AudioInterfaceForQt::reinitialize(int samplingRate, int channelCount,
                                       QAudioDevice deviceInfo,
                                       int bufferSizeMS) {
  exit();

  mDeviceInfo = deviceInfo;
  mFormat.setSampleRate(samplingRate);
  mFormat.setChannelCount(channelCount);

  LogI("Audio reinitialize: requested rate=%d ch=%d, device='%s'",
      samplingRate, channelCount, deviceInfo.description().toStdString().c_str());

  // Règle 3 : la clé audio/input/sampleformat vaut "auto" par défaut (Input uniquement).
  // En mode Output, le synthétiseur génère du Int16 : on reste sur Int16 par défaut.
  QSettings s;
  const QString defaultFmt = (mMode == AudioMode::Input) ? "auto" : "int16";
  const QString fmt = s.value(mSettingsPrefix + "sampleformat", defaultFmt).toString();
  if (mMode == AudioMode::Output && fmt != "int16") {
      LogW("audio/output/sampleformat='%s' ignoré : Output forcé en Int16",
          fmt.toStdString().c_str());
  }

  auto supported = [&](QAudioFormat::SampleFormat f) {
      QAudioFormat probe = mFormat;
      probe.setSampleFormat(f);
      return deviceInfo.isFormatSupported(probe);
      };
  QAudioFormat::SampleFormat wanted = QAudioFormat::Int16;
  if (mMode == AudioMode::Input) {
      if (fmt == "float")      wanted = QAudioFormat::Float;
      else if (fmt == "int32") wanted = QAudioFormat::Int32;
      else if (fmt == "auto") {
          wanted = supported(QAudioFormat::Float) ? QAudioFormat::Float
              : supported(QAudioFormat::Int32) ? QAudioFormat::Int32
              : QAudioFormat::Int16;
      }
  }
  mFormat.setSampleFormat(wanted);

  LogI("Audio format chosen (before isFormatSupported): rate=%d ch=%d fmt=%d",
      mFormat.sampleRate(), mFormat.channelCount(), int(mFormat.sampleFormat()));

  // only necessary if default settings
  if (!deviceInfo.isFormatSupported(mFormat)) {
      LogW("Raw audio format not supported by backend, trying to proceed anyway "
          "or use preferred.");

      // V2 (audio 24/32 bits): en Input on accepte Float, Int32 et Int16.
      // En Output, seul Int16 est généré par le synthétiseur.
      auto isAcceptedFormat = [mode = mMode](QAudioFormat::SampleFormat f) {
          if (mode == AudioMode::Output) return f == QAudioFormat::Int16;
          return f == QAudioFormat::Float
              || f == QAudioFormat::Int32
              || f == QAudioFormat::Int16;
          };

      // 1) Essayer le format préféré du device s'il est accepté et compatible en canaux.
      QAudioFormat preferred = deviceInfo.preferredFormat();
      if (preferred.isValid()
          && preferred.channelCount() == mFormat.channelCount()
          && isAcceptedFormat(preferred.sampleFormat())) {
          if (preferred.sampleRate() != mFormat.sampleRate()) {
              LogW("Using preferred format: rate CHANGED from %d to %d, channels=%d, format=%d",
                  mFormat.sampleRate(), preferred.sampleRate(),
                  preferred.channelCount(), preferred.sampleFormat());
          }
          else {
              LogW("Using preferred format: rate=%d, channels=%d, format=%d",
                  preferred.sampleRate(), preferred.channelCount(),
                  preferred.sampleFormat());
          }
          mFormat = preferred;
      }
      else {
          // 2) Repli explicite : Float, puis Int32, puis Int16 (ou Int16 seul en Output).
          const std::initializer_list<QAudioFormat::SampleFormat> candidates =
              (mMode == AudioMode::Input)
              ? std::initializer_list<QAudioFormat::SampleFormat>{ QAudioFormat::Float, QAudioFormat::Int32, QAudioFormat::Int16 }
          : std::initializer_list<QAudioFormat::SampleFormat>{ QAudioFormat::Int16 };

          for (auto f : candidates) {
              QAudioFormat probe = mFormat;
              probe.setSampleFormat(f);
              if (deviceInfo.isFormatSupported(probe)) {
                  LogW("Fallback format accepted: rate=%d, channels=%d, format=%d",
                      probe.sampleRate(), probe.channelCount(), f);
                  mFormat = probe;
                  break;
              }
          }
      }

      if (!isAcceptedFormat(mFormat.sampleFormat())) {
          LogW("Sample format not supported (requires Float, Int32 or Int16). "
              "QAudioSource/Sink may convert.");
      }
  }



  QAudio::Error err = createDevice(mFormat, deviceInfo, bufferSizeMS);
  if (err != QAudio::NoError) {
      LogE("Error creating audio device with error %d", err);
      return;
  }

  LogI("Initialized audio using device: %s", getDeviceName().c_str());

  LogI("reinitialize: getDevice() = %p", (void*)getDevice());


  // V2 (audio 24/32 bits): si le device est déjà posé, propager le format.
 // Sinon, ce sera fait à l'appel de setDevice() par le core.
  propagateRawFormat(getDevice());

  // V2: log du format effectif retenu (pour diagnostic)
  LogI("Audio input format: rate=%d ch=%d fmt=%d", mFormat.sampleRate(),
      mFormat.channelCount(), int(mFormat.sampleFormat()));

  s.setValue(mSettingsPrefix + "samplerate",
      QVariant::fromValue(mFormat.sampleRate()));
  s.setValue(mSettingsPrefix + "channels",
      QVariant::fromValue(mFormat.channelCount()));
  s.setValue(mSettingsPrefix + "devicename",
      QVariant::fromValue(mDeviceInfo.description()));
  s.setValue(mSettingsPrefix + "buffersize", QVariant::fromValue(bufferSizeMS));
  // V2: format effectif retenu, pour le journal et le diagnostic.
  s.setValue(mSettingsPrefix + "sampleformat_resolved",
      QVariant::fromValue(int(mFormat.sampleFormat())));

}

void AudioInterfaceForQt::init() {
  QSettings s;

  // get device info
  mDeviceInfo = QAudioDevice(); // Null device
  QString deviceName = s.value(mSettingsPrefix + "devicename").toString();

  // Helper to find device
  auto findDevice = [&](const QList<QAudioDevice> &devices) {
    if (deviceName.isEmpty())
      return QAudioDevice();
    for (const auto &d : devices) {
      if (d.description() == deviceName)
        return d;
    }
    return QAudioDevice();
  };

  if (mMode == AudioMode::Input) {
    QList<QAudioDevice> devices = QMediaDevices::audioInputs();
    mDeviceInfo = findDevice(devices);
    if (mDeviceInfo.isNull())
      mDeviceInfo = QMediaDevices::defaultAudioInput();
  } else {
    QList<QAudioDevice> devices = QMediaDevices::audioOutputs();
    mDeviceInfo = findDevice(devices);
    if (mDeviceInfo.isNull())
      mDeviceInfo = QMediaDevices::defaultAudioOutput();
  }

  // get format
  mFormat.setSampleRate(s.value(mSettingsPrefix + "samplerate",
                                QVariant::fromValue(mFormat.sampleRate()))
                            .toInt());
  mFormat.setChannelCount(s.value(mSettingsPrefix + "channels",
                                  QVariant::fromValue(mFormat.channelCount()))
                              .toInt());

  // these settings are required
  if (mMode == AudioMode::Input) {
    mFormat.setChannelCount(1);
  }

  // buffer size
  int bufferSize = s.value(mSettingsPrefix + "buffersize",
                           QVariant::fromValue(DEFAULT_BUFFER_SIZE_MS))
                       .toInt();

  // initialize device
  reinitialize(mFormat.sampleRate(), mFormat.channelCount(), mDeviceInfo,
               bufferSize);
}

const std::string AudioInterfaceForQt::getDeviceName() const {
  return mDeviceInfo.description().toStdString();
}

int AudioInterfaceForQt::getSamplingRate() const {
  return mFormat.sampleRate();
}

int AudioInterfaceForQt::getChannelCount() const {
  return mFormat.channelCount();
}

PCMDevice *AudioInterfaceForQt::getDevice() const {
  return mPCMDevice.getDevice();
}

void AudioInterfaceForQt::setDevice(PCMDevice *device) {
  mPCMDevice.setDevice(device);
  // V2 (audio 24/32 bits): le device vient d'être posé, on peut enfin
  // propager le format au recorder. C'est ici que ça doit se faire,
  // pas dans reinitialize(), car à ce moment-là le device est null.
  propagateRawFormat(device);
}

int AudioInterfaceForQt::getBufferSizeMS() const {
  QSettings s;
  return s
      .value(mSettingsPrefix + "buffersize",
             QVariant::fromValue(DEFAULT_BUFFER_SIZE_MS))
      .toInt();
}

void AudioInterfaceForQt::propagateRawFormat(PCMDevice* device) {
    if (mMode != AudioMode::Input) return;   // <-- rejet des output
    if (auto* rec = dynamic_cast<AudioRecorder*>(device)) {
        AudioRecorder::RawFormat raw =
            mFormat.sampleFormat() == QAudioFormat::Float
            ? AudioRecorder::RawFormat::Float
            : mFormat.sampleFormat() == QAudioFormat::Int32
            ? AudioRecorder::RawFormat::Int32
            : AudioRecorder::RawFormat::Int16;
        rec->setRawFormat(raw);
        LogI("Raw format propagated to recorder: %d (fmt=%d)",
            int(raw), int(mFormat.sampleFormat()));
    }
    else if (device != nullptr) {
        LogW("getDevice() n'est pas un AudioRecorder : setRawFormat ignoré");
    }
}
