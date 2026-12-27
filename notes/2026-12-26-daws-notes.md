Chat lesson: https://share.gemini.google/veq0ICoyl2mm

Notes:

- DAW's are more like real time software such as flight control app
    - this engine that handles the audio streams is the backbone of how everything works, one delay can cause cracking and other unwanted noises

- how we capture wave
    - sound in essense is a variation of air pressue over time, it moved our eardrum back and forth
    - to capture it digital, we capture the pressue changes as a continous electrical voltages
    - ADC (analog to digital converter) converts that continous e voltages into digits
    - DAC then pushes back out the same voltages


- each measure the ADC takes is called samples, the number of samples per second is the sample rate
- aliasing happens when we're sampling slower than time to complete cycle, and so things look like they are going backwards
    - the general rule is that to avoid alias we take two snapshots per cycle

- bit depth governs how we measure amplitude/height
    - essentially think of a vertical ruler we use, generally we can use 24 bit rulers, we then just measure the voltage using that, if anything falls in between two tics we just round (quantization error), it creates what's known as noise floor


- samples coming from ADC are 24 bit fixed point ints
    - DAW's convert them into 32 bit or 64 bit floating points numbers
    - normalized so that numbers sit between -1 and 1
    - main reason we switch to floating point numbers is due to the computation we have to do in the DAW, without it we may clip destroying the sound

- we usually work with double buffering - buffer A can be sent to speaker while buffer B is being filled
    - the general contract is that the  DAW and audio driver work together and share the same buffers to serve to the consumer
    - we use an audio callback to register with the audio driver, the OS then starts a highest priority thread and calls the function we registered


- real time safety refers to the rule of never exucting anything with unbounded time
    - anything working with the audio callback thread must remain lock free
    - use atomic vars, SPSC (single producer, single consumer)

- audio tracks "references" the files, this is so that it is non destructive
    - a clip  is metadata  the  captures the slices copy and things done to the audio track

- zero-crossing smooths out clicking noise produced by instanous  jumps that may contain infinite high frequency

- time in midi is measured  in pulses per quarter note (PPQN)
-  to sum it up:
    - audio clips contains:
        - comes from audio tracks
        - clips
    - Midi
        - measured in pulse per quarter note

- DAW uses directed acyclic graph to model the mixer
    - every track, effect, and bus is a node
    - every virtual cable or midi is a directed edge

- we apply the pan law so that we perserve loudness when we pan

- send (beside main output) taps a copy of the tracks audio and route it in parallel to an Aux Bus or return track
    - we can decide if a send taps the signal pre fader or post fader

- plugin delay compensation (PDC)
    - there's cases where plugins need to look into the future to compute something, hence there's going to be some delay
        - to fix this, DAW's require plugins to report latency in samples
        - whenever the audio graph changes, the DAW goes through the DAG to compute longest latency path
            - this way we can sync other ones that may finish faster

- the DAW splits work into decoupled threads:
    - audio, disk streaming, and UI
    - these must remain lock free

    - real time audio thread
        - traverse audio graph (the DAG)
        - uses DSP worker threads
        - this never touches drive, or allocates mem
    - disk streaming thread
        - for every acive audio clip on the timeline, it reads the proceeding seconds into something called the Ring Buffer in mem
        - this ring buffer can be read by the real tmie audio thread
    - UI Thread also the main thread
        - uses lock free single prod, single con, command queue
        - this queue is where the real time audio audio thread pops pointer from that graph, then pushes things into GC for the ui thread to clean up


- when we export to 16 bit formats, and we are using 32 bit floating point in DAW, we use dithering to avoid quantization distortion 


# Qs
- sends sit beside the main output, do these both get output or is it only send, is the send the main master bus
- need to cover sample accurate automation, still not sure what this is
- why do we ned to truncate bit depth from 32 bit to 16bit? why doesn't there exist a format that's 32 bit
