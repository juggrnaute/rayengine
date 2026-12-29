// RayEngine - MP4s on a Mac, with AVFoundation's H.264 encoder (the chip's own): VideoWriter.h.
// Copyright (c) 2026 RayEngine contributors.

#include "video/VideoWriter.h"

#include "project/AssetMeta.h"   // ToUtf8

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <unistd.h>

namespace ray
{
    namespace
    {
        std::string Reason(const char* what, NSError* why)
        {
            std::string text = what;
            if (why && why.localizedDescription)
                text += std::string(" (") + why.localizedDescription.UTF8String + ")";
            return text;
        }

        class MovieWriter final : public VideoWriter
        {
        public:
            explicit MovieWriter(const VideoFormat& format) : m_format(format) {}
            ~MovieWriter() override
            {
                if (m_writer && m_writer.status == AVAssetWriterStatusWriting)
                    [m_writer cancelWriting];
            }

            bool Open(const std::filesystem::path& file, std::string& error)
            {
                @autoreleasepool
                {
                    NSURL* url = [NSURL fileURLWithFileSystemRepresentation:file.c_str() isDirectory:NO relativeToURL:nil];
                    NSError* why = nil;
                    m_writer = [AVAssetWriter assetWriterWithURL:url fileType:AVFileTypeMPEG4 error:&why];
                    if (!m_writer)
                    {
                        error = Reason("macOS couldn't start the video", why);
                        return false;
                    }
                    NSDictionary* settings = @{
                        AVVideoCodecKey : AVVideoCodecTypeH264,
                        AVVideoWidthKey : @(m_format.width),
                        AVVideoHeightKey : @(m_format.height),
                        // (How ToNv12 made the colours, so players undo the same.)
                        AVVideoColorPropertiesKey : @{
                            AVVideoColorPrimariesKey : AVVideoColorPrimaries_ITU_R_709_2,
                            AVVideoTransferFunctionKey : AVVideoTransferFunction_ITU_R_709_2,
                            AVVideoYCbCrMatrixKey : AVVideoYCbCrMatrix_ITU_R_709_2
                        },
                        AVVideoCompressionPropertiesKey : @{
                            AVVideoAverageBitRateKey : @(MovieBitRate(m_format)),
                            AVVideoExpectedSourceFrameRateKey : @(m_format.frameRate),
                            AVVideoProfileLevelKey : AVVideoProfileLevelH264HighAutoLevel
                        }
                    };
                    if (![m_writer canApplyOutputSettings:settings forMediaType:AVMediaTypeVideo])
                    {
                        error = "this Mac's video encoder can't make this size: try a smaller Size, or Pictures";
                        return false;
                    }
                    m_input = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:settings];
                    m_input.expectsMediaDataInRealTime = NO;
                    NSDictionary* pixels = @{
                        (__bridge NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
                        (__bridge NSString*)kCVPixelBufferWidthKey : @(m_format.width),
                        (__bridge NSString*)kCVPixelBufferHeightKey : @(m_format.height)
                    };
                    m_pictures = [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:m_input
                                                                                                  sourcePixelBufferAttributes:pixels];
                    [m_writer addInput:m_input];
                    if (![m_writer startWriting])
                    {
                        error = Reason("macOS' video encoder wouldn't start", m_writer.error);
                        return false;
                    }
                    [m_writer startSessionAtSourceTime:kCMTimeZero];
                    return true;
                }
            }

            bool Add(const uint8_t* rgba, size_t pitch, std::string& error) override
            {
                @autoreleasepool
                {
                    while (!m_input.readyForMoreMediaData && m_writer.status == AVAssetWriterStatusWriting)
                        usleep(1000);   // (the encoder catching up)
                    CVPixelBufferRef picture = nullptr;
                    if (m_writer.status != AVAssetWriterStatusWriting || !m_pictures.pixelBufferPool
                        || CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, m_pictures.pixelBufferPool, &picture) != kCVReturnSuccess)
                    {
                        error = Reason("macOS' video encoder stopped", m_writer.error);
                        return false;
                    }
                    CVPixelBufferLockBaseAddress(picture, 0);
                    ToNv12(rgba, pitch, m_format.width, m_format.height,
                        static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(picture, 0)), CVPixelBufferGetBytesPerRowOfPlane(picture, 0),
                        static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(picture, 1)), CVPixelBufferGetBytesPerRowOfPlane(picture, 1));
                    CVPixelBufferUnlockBaseAddress(picture, 0);
                    const BOOL added = [m_pictures appendPixelBuffer:picture withPresentationTime:CMTimeMake(m_next, int32_t(m_format.frameRate))];
                    CVPixelBufferRelease(picture);
                    if (!added)
                    {
                        error = Reason("macOS' video encoder stopped", m_writer.error);
                        return false;
                    }
                    ++m_next;
                    return true;
                }
            }

            bool Finish(std::string& error) override
            {
                @autoreleasepool
                {
                    [m_input markAsFinished];
                    [m_writer endSessionAtSourceTime:CMTimeMake(m_next, int32_t(m_format.frameRate))];
                    dispatch_semaphore_t done = dispatch_semaphore_create(0);
                    [m_writer finishWritingWithCompletionHandler:^{
                        dispatch_semaphore_signal(done);
                    }];
                    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
                    const bool ok = m_writer.status == AVAssetWriterStatusCompleted;
                    if (!ok)
                        error = Reason("the video couldn't be finished", m_writer.error);
                    return ok;
                }
            }

        private:
            VideoFormat m_format;
            AVAssetWriter* m_writer = nil;
            AVAssetWriterInput* m_input = nil;
            AVAssetWriterInputPixelBufferAdaptor* m_pictures = nil;
            int64_t m_next = 0;
        };
    }

    bool CanWriteMovies() { return true; }

    std::unique_ptr<VideoWriter> MakeMovieWriter(const std::filesystem::path& file, const VideoFormat& format, std::string& error)
    {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec)
        {
            error = "couldn't make the folder " + ToUtf8(file.parent_path()) + " (" + ec.message() + ")";
            return nullptr;
        }
        auto writer = std::make_unique<MovieWriter>(format);
        if (!writer->Open(file, error))
            return nullptr;
        return writer;
    }
}
