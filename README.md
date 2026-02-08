# t-invest-robot

## RTSP receive example (FFmpeg + C++)

Build:

```
g++ examples/rtsp_receive.cpp -o rtsp_receive \
  $(pkg-config --cflags --libs libavformat libavcodec libavutil)
```

Run:

```
./rtsp_receive rtsp://user:pass@host:port/path
```

Notes:

- The example forces RTSP over TCP. To try UDP, change `rtsp_transport` to `udp`.
- `stimeout` is in microseconds and controls initial connection timeout.