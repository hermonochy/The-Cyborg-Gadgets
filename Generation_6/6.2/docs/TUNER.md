# Tuner

*Tuner* listens through the microphones and shows the note, its octave, its frequency, the target and the distance in cents (hundredths of a semitone). It is made for one instrument playing one note. The Metronome is one tap away, and the other way round.

- **Large letter:** the nearest note. **Needle:** 50 cents to each side; the green zone counts as in tune.
- **Bar:** loudness. **"% sure":** how well the sound repeats itself.
- After the sound ends, the last reading stays in grey for a moment.
- The screen stays on while the tuner listens. The microphones are off everywhere else.

## Instruments

*Settings > Instrument* limits the search to what the instrument can play, which prevents wrong octaves.

| Instrument | Written note against sounding note | Range that is listened for |
|---|---|---|
| Chromatic | as it sounds | C1 to G7 |
| **Violin** | open strings G3 D4 A4 E5 | G3 to G7 |
| Viola, cello, double bass | open strings | |
| **Clarinet in B♭** | sounds a tone lower (written C5 = B♭4) | D3 to B♭6 |
| Clarinet in A, in E♭ | a minor third lower, a minor third higher | |
| Bass clarinet | a ninth lower, as in treble clef | |
| Flute, oboe | as written | |
| Alto, tenor saxophone, trumpet in B♭, horn in F | transposed | |
| Guitar, ukulele | open strings | |

- **Written notes** (on): the large letter is the note you finger; the line below gives the sounding one. Switch it off to see concert pitch.
- **Strings:** the nearest open string lights up. Tap one to hold on to it, for a string that is far off.
- **Pure fifths** (on): violin, viola and cello strings are tuned to each other in exact fifths from A, as players do. The outer strings then differ by 2 to 4 cents from a piano. Switch it off for equal temperament.
- **Pitch of A4:** 400 to 480 Hz. **In tune within:** 1 to 25 cents, normally 5.

## Reference tones

The loudspeaker button opens them: any note, octave, volume, until stopped or for 2 to 60 seconds, and the open strings with one tap. Deep notes get soft harmonics, because the small speaker hardly reproduces their fundamental. The microphones are off while a tone sounds and come back a third of a second later, so the tuner never hears itself.

## How it measures

1. The two microphones are mixed and halved to 22,050 samples a second.
2. Every 46 ms, the last 93 ms are compared with themselves at every delay (normalised autocorrelation, the *McLeod pitch method*). A Fourier transform makes that quick; on the watch it uses the ESP32-S3's vector instructions through ESP-DSP. The strongest line of the spectrum plays no part, because harmonics are often stronger than the fundamental.
3. The first delay that matches nearly as well as the best one is the period. For high notes, whose period is only a handful of samples, the curve is computed exactly between the samples. Then up to 64 periods are measured together, which makes the result precise.
4. A result needs 86% confidence and has to stand out from the noise of the room, which is learnt continuously.
5. A jump to another note must come twice in a row, a jump to an octave four times. Five results are combined by their median; small changes move the needle slowly, large ones at once.

The calculation runs on the second core; the interface stays free.

## How well it works

On a PC, with the same code:

| | Result |
|---|---|
| Computed tones, E1 to G7, without noise | right within 0.6 cents |
| Computed violin-like and clarinet-like tones with noise | right within 3 cents |
| Fundamental at a twentieth of its harmonics, up to 2.6 kHz | right |
| **15 recordings of a violin**, G3 to C7 | every reading shows the right note |
| **10 recordings of a clarinet**, D3 to D6 | every reading shows the right note |
| Cello, double bass, flute, trumpet, saxophone | 99.8% of readings right |
| Guitar | right, except the four lowest strings' notes late in their decay, when the octave can appear |

The recordings are from [tonejs-instruments](https://github.com/nbrosowsky/tonejs-instruments) (CC BY 3.0) and are not part of this project. An eleventh clarinet file, labelled F♯6, holds an F6; the tuner said so.

**Not tried on the watch:** its microphones, its speaker, room noise at the wrist, and how much of the processor the calculation takes. Compare it with a tuner you trust first.

## Extending it

An instrument is one line in `src/apps/tuner/Instruments.cpp`: name, description, semitones between sounding and written note, lowest and highest sounding note, open strings. Notes are MIDI numbers, A4 is 69.

```cpp
{"Mandolin", "G3 D4 A4 E5", 0, 55, 93, {55, 62, 69, 76}, true},
```

The detector is `src/media/PitchDetector.cpp` and knows nothing about instruments or the interface.
