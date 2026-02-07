#include <iostream>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
}

static std::string av_error_to_string(int err) {
  char buffer[AV_ERROR_MAX_STRING_SIZE] = {0};
  av_strerror(err, buffer, sizeof(buffer));
  return std::string(buffer);
}

static void log_error(const std::string& message, int err) {
  std::cerr << message << ": " << av_error_to_string(err) << std::endl;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "Usage: " << argv[0] << " <rtsp_url>\n";
    return 1;
  }

  const char* url = argv[1];
  av_log_set_level(AV_LOG_ERROR);
  avformat_network_init();

  AVFormatContext* format_ctx = nullptr;
  AVDictionary* options = nullptr;
  av_dict_set(&options, "rtsp_transport", "tcp", 0);
  av_dict_set(&options, "stimeout", "5000000", 0);
  av_dict_set(&options, "max_delay", "500000", 0);

  int ret = avformat_open_input(&format_ctx, url, nullptr, &options);
  av_dict_free(&options);
  if (ret < 0) {
    log_error("avformat_open_input failed", ret);
    avformat_network_deinit();
    return 1;
  }

  ret = avformat_find_stream_info(format_ctx, nullptr);
  if (ret < 0) {
    log_error("avformat_find_stream_info failed", ret);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  int video_stream_index = -1;
  for (unsigned int i = 0; i < format_ctx->nb_streams; ++i) {
    if (format_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
      video_stream_index = static_cast<int>(i);
      break;
    }
  }

  if (video_stream_index == -1) {
    std::cerr << "No video stream found.\n";
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  AVCodecParameters* codecpar = format_ctx->streams[video_stream_index]->codecpar;
  const AVCodec* decoder = avcodec_find_decoder(codecpar->codec_id);
  if (!decoder) {
    std::cerr << "Decoder not found for codec_id " << codecpar->codec_id << "\n";
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  AVCodecContext* codec_ctx = avcodec_alloc_context3(decoder);
  if (!codec_ctx) {
    std::cerr << "avcodec_alloc_context3 failed\n";
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  ret = avcodec_parameters_to_context(codec_ctx, codecpar);
  if (ret < 0) {
    log_error("avcodec_parameters_to_context failed", ret);
    avcodec_free_context(&codec_ctx);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  ret = avcodec_open2(codec_ctx, decoder, nullptr);
  if (ret < 0) {
    log_error("avcodec_open2 failed", ret);
    avcodec_free_context(&codec_ctx);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  if (!packet || !frame) {
    std::cerr << "av_packet_alloc or av_frame_alloc failed\n";
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec_ctx);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    return 1;
  }

  int64_t frame_count = 0;
  bool stop = false;

  while (!stop) {
    ret = av_read_frame(format_ctx, packet);
    if (ret == AVERROR_EOF) {
      break;
    }
    if (ret < 0) {
      log_error("av_read_frame failed", ret);
      break;
    }

    if (packet->stream_index == video_stream_index) {
      ret = avcodec_send_packet(codec_ctx, packet);
      if (ret < 0) {
        log_error("avcodec_send_packet failed", ret);
        stop = true;
      }

      while (!stop) {
        ret = avcodec_receive_frame(codec_ctx, frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
          break;
        }
        if (ret < 0) {
          log_error("avcodec_receive_frame failed", ret);
          stop = true;
          break;
        }
        ++frame_count;
        std::cout << "Frame " << frame_count << " "
                  << frame->width << "x" << frame->height
                  << " pts=" << frame->pts << "\n";
        av_frame_unref(frame);
      }
    }

    av_packet_unref(packet);
  }

  avcodec_send_packet(codec_ctx, nullptr);
  while (true) {
    ret = avcodec_receive_frame(codec_ctx, frame);
    if (ret == AVERROR_EOF || ret == AVERROR(EAGAIN)) {
      break;
    }
    if (ret < 0) {
      log_error("avcodec_receive_frame failed during drain", ret);
      break;
    }
    ++frame_count;
    std::cout << "Frame " << frame_count << " "
              << frame->width << "x" << frame->height
              << " pts=" << frame->pts << "\n";
    av_frame_unref(frame);
  }

  av_frame_free(&frame);
  av_packet_free(&packet);
  avcodec_free_context(&codec_ctx);
  avformat_close_input(&format_ctx);
  avformat_network_deinit();

  return 0;
}
