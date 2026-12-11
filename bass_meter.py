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


def lighting_mode(level):
    if level >= -18:
        return "CHASE"
    if level >= -30:
        return "DOUBLE"
    if level >= -36:
        return "FLASH"
    if level >= -45:
        return "PULSE"
    return "FADE"


class Lighting:
    """Drive the existing ESP32 fast mode while preserving the raw bass gauge."""

    def __init__(self):
        self.previous_mix = -60
        self.previous_bass = -60
        self.last_hit = -math.inf
        self.fast_until = -math.inf
        self.average = None

    def update(self, bass, mix, now, seconds):
        if mix < -50:
            self.__init__()
            return -60

        if self.average is None:
            self.average = mix
        # Compare the full mix against its recent six-second level.
        rise = mix - self.average
        self.average += (1 - math.exp(-seconds / 6)) * rise

        activity = max(bass, mix)
        attack = max(mix - self.previous_mix, bass - self.previous_bass)
        self.previous_mix = mix
        self.previous_bass = bass
        if attack >= 4 and mix >= -36 and now - self.last_hit >= 0.16:
            if now - self.last_hit <= 0.8:
                self.fast_until = now + 0.85
            self.last_hit = now

        if mix >= -32 and rise >= 5:
            self.fast_until = now + 0.85
        if activity >= -18:
            self.fast_until = max(self.fast_until, now + 0.35)
        if now < self.fast_until:
            # Send a lighting level in the fast range even on quieter beats.
            return max(activity, min(0, mix + 9))
        return activity


def main():
    import pyaudiowpatch as audio

    parser = argparse.ArgumentParser()
    parser.add_argument("--port", help="ESP32 serial port, for example COM4")
    args = parser.parse_args()
    connection = nullcontext(None)
    if args.port:
        import serial
        try:
            connection = serial.Serial(args.port, 115200, write_timeout=1)
        except serial.SerialException as error:
            raise SystemExit(f"Cannot open {args.port}. Close other meters and Serial Monitor. {error}")
    with connection as board, audio.PyAudio() as host:
        device = host.get_default_wasapi_loopback()
        rate = int(device["defaultSampleRate"])
        channels = device["maxInputChannels"]
        frames = 4096
        print(f"USB output: {args.port or 'OFF (use --port COM5 to enable lights)'}")
        print(f"Listening to {device['name']} | Ctrl+C to stop")
        with host.open(format=audio.paFloat32, channels=channels, rate=rate,
                       input=True, input_device_index=device["index"],
                       frames_per_buffer=frames) as stream:
            lighting = Lighting()
            last_read = time.monotonic()
            while True:
                if stream.get_read_available() >= frames:
                    raw = stream.read(frames, exception_on_overflow=False)
                    samples = np.frombuffer(raw, np.float32).reshape(-1, channels)
                    level = bass_rms(samples, rate)
                    mix = 20 * math.log10(max(0.001, math.sqrt(np.mean(samples ** 2))))
                    last_read = time.monotonic()
                elif time.monotonic() - last_read < 2 * frames / rate:
                    time.sleep(0.01)
                    continue
                else:
                    level = 0.0
                    mix = -60
                    time.sleep(0.03)
                db = max(-60, 20 * math.log10(max(level, 0.001)))
                bars = min(30, round((db + 60) / 2))
                drive = lighting.update(db, mix, time.monotonic(), frames / rate)
                mode = lighting_mode(drive)
                if board is not None:
                    # D450 starts pulses. D300 starts flashes, D180 double bursts, D80 chase.
                    attenuation = round(-min(drive, 0.0) * 10)
                    # Older sketches only read bars. Send the precise value last
                    # so newer sketches use it for the same lighting update.
                    legacy = min(30, int((min(drive, 0) + 60) / 2))
                    board.write(f"{legacy}\nD{attenuation}\n".encode("ascii"))
                print(f"\rBass 40-200 Hz [{('#' * bars):30}] {db:5.1f} dBFS  {mode:4}",
                      end="", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print()
    except (OSError, RuntimeError, LookupError) as error:
        raise SystemExit(f"Check the default Windows playback device: {error}")
