"""Windows playback bass meter. Install numpy and PyAudioWPatch, then run this file."""

import argparse
from contextlib import nullcontext
import math
import time

import numpy as np


def bass_rms(samples, rate):
    """Return 40-200 Hz RMS across channels for a frames-by-channels block."""
    frames = len(samples)
    window = np.hanning(frames)
    frequencies = np.fft.rfftfreq(frames, 1 / rate)
    band = (frequencies >= 40) & (frequencies <= 200)
    spectrum = np.fft.rfft(samples * window[:, None], axis=0)
    power = np.abs(spectrum[band]) ** 2
    return math.sqrt(2 * power.sum(axis=0).mean() / (frames * (window @ window)))


def main():
    import pyaudiowpatch as audio

    parser = argparse.ArgumentParser()
    parser.add_argument("--port", help="ESP32 serial port, for example COM4")
    args = parser.parse_args()
    connection = nullcontext(None)
    if args.port:
        import serial
        connection = serial.Serial(args.port, 115200, write_timeout=1)
    with connection as board, audio.PyAudio() as host:
        device = host.get_default_wasapi_loopback()
        rate = int(device["defaultSampleRate"])
        channels = device["maxInputChannels"]
        frames = 4096
        print(f"Listening to {device['name']} | Ctrl+C to stop")
        with host.open(format=audio.paFloat32, channels=channels, rate=rate,
                       input=True, input_device_index=device["index"],
                       frames_per_buffer=frames) as stream:
            last_read = time.monotonic()
            while True:
                if stream.get_read_available() >= frames:
                    raw = stream.read(frames, exception_on_overflow=False)
                    samples = np.frombuffer(raw, np.float32).reshape(-1, channels)
                    level = bass_rms(samples, rate)
                    last_read = time.monotonic()
                elif time.monotonic() - last_read < 2 * frames / rate:
                    time.sleep(0.01)
                    continue
                else:
                    level = 0.0
                    time.sleep(0.03)
                db = max(-60, 20 * math.log10(max(level, 0.001)))
                bars = min(30, round((db + 60) / 2))
                if board is not None:
                    # D180 represents -18.0 dBFS, matching the displayed precision.
                    attenuation = round(-min(db, 0.0) * 10)
                    board.write(f"D{attenuation}\n".encode("ascii"))
                print(f"\rBass 40-200 Hz [{('#' * bars):30}] {db:5.1f} dBFS",
                      end="", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print()
    except (OSError, RuntimeError, LookupError) as error:
        raise SystemExit(f"Check the default Windows playback device: {error}")
