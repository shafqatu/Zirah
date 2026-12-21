#include "capturegrabber.h"

#include "capture.h"

namespace portal
{
namespace
{
class CaptureGrabber : public Grabber
{
  public:
    bool available() const override { return m_client.available(); }
    void setLabel(const QString &label) override { m_client.setLabel(label); }

    Grab grab(const Target &target, int flags) override
    {
        ZirahCapture::Shot shot;
        switch (target.kind) {
        case Target::Output: shot = m_client.captureOutput(target.output, flags); break;
        case Target::View: shot = m_client.captureView(target.viewId, flags); break;
        case Target::Region: shot = m_client.captureRegion(target.region, flags); break;
        case Target::None: shot.error = QStringLiteral("invalid"); break;
        }
        Grab g;
        g.image = shot.image;
        g.scale = shot.scale;
        g.logical = shot.logical;
        g.error = shot.error;
        if (!shot.ok()) {
            // The client's reasons, by what the share does next
            if (shot.error == QLatin1String("locked")) g.fail = Grab::Locked;
            else if (shot.error == QLatin1String("gone")) g.fail = Grab::Gone;
            else if (shot.error == QLatin1String("busy") || shot.error == QLatin1String("timeout")) g.fail = Grab::Busy;
            else g.fail = Grab::Other;
        }
        return g;
    }

  private:
    ZirahCapture::Client m_client;
};
}

std::unique_ptr<Grabber> makeCaptureGrabber()
{
    return std::make_unique<CaptureGrabber>();
}
}
