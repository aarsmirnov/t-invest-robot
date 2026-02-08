#include <iostream>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
}

static void log_error(const char *message, int errnum) {
    char errbuf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errnum, errbuf, sizeof(errbuf));
    std::cerr << message << ": " << errbuf << "\n";
}

static int decode_packet(AVCodecContext *decoder_ctx, AVPacket *packet, AVFrame *frame,
                         int64_t *frame_count) {
    int ret = avcodec_send_packet(decoder_ctx, packet);
    if (ret < 0) {
        return ret;
    }

    while (ret >= 0) {
        ret = avcodec_receive_frame(decoder_ctx, frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return 0;
        }
        if (ret < 0) {
            return ret;
        }

        ++(*frame_count);
        std::cout << "Frame " << *frame_count << ": " << frame->width << "x" << frame->height
                  << " pts=" << frame->pts << "\n";
        av_frame_unref(frame);
    }

    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " rtsp://user:pass@host:port/path\n";
        return 1;
    }

    const char *url = argv[1];
    avformat_network_init();

    AVFormatContext *format_ctx = nullptr;
    AVDictionary *options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0);
    av_dict_set(&options, "stimeout", "5000000", 0);

    int ret = avformat_open_input(&format_ctx, url, nullptr, &options);
    av_dict_free(&options);
    if (ret < 0) {
        log_error("Failed to open RTSP input", ret);
        avformat_network_deinit();
        return 1;
    }

    ret = avformat_find_stream_info(format_ctx, nullptr);
    if (ret < 0) {
        log_error("Failed to read stream info", ret);
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    AVCodec *decoder = nullptr;
    int video_stream_index =
        av_find_best_stream(format_ctx, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (video_stream_index < 0 || !decoder) {
        log_error("No video stream found", video_stream_index);
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    AVCodecContext *decoder_ctx = avcodec_alloc_context3(decoder);
    if (!decoder_ctx) {
        std::cerr << "Failed to allocate decoder context\n";
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    ret = avcodec_parameters_to_context(
        decoder_ctx, format_ctx->streams[video_stream_index]->codecpar);
    if (ret < 0) {
        log_error("Failed to copy codec parameters", ret);
        avcodec_free_context(&decoder_ctx);
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    ret = avcodec_open2(decoder_ctx, decoder, nullptr);
    if (ret < 0) {
        log_error("Failed to open decoder", ret);
        avcodec_free_context(&decoder_ctx);
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    if (!packet || !frame) {
        std::cerr << "Failed to allocate packet/frame\n";
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&decoder_ctx);
        avformat_close_input(&format_ctx);
        avformat_network_deinit();
        return 1;
    }

    int64_t frame_count = 0;
    while ((ret = av_read_frame(format_ctx, packet)) >= 0) {
        if (packet->stream_index == video_stream_index) {
            ret = decode_packet(decoder_ctx, packet, frame, &frame_count);
            if (ret < 0) {
                log_error("Decode error", ret);
                break;
            }
        }
        av_packet_unref(packet);
    }

    ret = decode_packet(decoder_ctx, nullptr, frame, &frame_count);
    if (ret < 0 && ret != AVERROR_EOF) {
        log_error("Flush error", ret);
    }

    av_packet_free(&packet);
    av_frame_free(&frame);
    avcodec_free_context(&decoder_ctx);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();

    return 0;
}
