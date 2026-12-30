#include "wayland.h"
#include "control.h"
#include "store.h"
#include <fcntl.h>
#include <unistd.h>
#include <wayland-client.h>

namespace {
class Monitor : public QObject {
  public:
    wl_display* display = nullptr;
    wl_seat* seat = nullptr;
    ext_data_control_manager_v1* manager = nullptr;
    ext_data_control_device_v1* device = nullptr;
    QHash<ext_data_control_offer_v1*, QStringList> formats;
    Capture receive;
    std::function<void()> failed;
    using QObject::QObject;
    ~Monitor() {
        if (device)
            ext_data_control_device_v1_destroy(device);
        if (seat)
            wl_seat_destroy(seat);
        if (manager)
            ext_data_control_manager_v1_destroy(manager);
        if (display)
            wl_display_disconnect(display);
    }
    void read(ext_data_control_offer_v1* offer, QString mime) {
        int p[2];
        if (pipe2(p, O_CLOEXEC) < 0) {
            failed();
            return;
        }
        fcntl(p[0], F_SETFL, O_NONBLOCK);
        ext_data_control_offer_v1_receive(offer, mime.toUtf8().constData(), p[1]);
        close(p[1]);
        auto reader = new QSocketNotifier(p[0], QSocketNotifier::Read, this);
        connect(reader, &QObject::destroyed, [fd = p[0]] { close(fd); });
        auto deadline = new QTimer(reader);
        deadline->setSingleShot(true);
        connect(deadline, &QTimer::timeout, reader, [this, reader] {
            reader->setEnabled(false);
            reader->deleteLater();
            failed();
        });
        deadline->start(30000);
        connect(reader, &QSocketNotifier::activated, reader,
                [this, reader, mime, deadline, data = QByteArray()]() mutable {
                    char chunk[65536];
                    for (;;) {
                        auto n = ::read(reader->socket(), chunk, sizeof chunk);
                        if (n < 0 && (errno == EAGAIN || errno == EINTR))
                            return;
                        if (n > 0 && data.size() + n <= 256LL * 1024 * 1024) {
                            data.append(chunk, n);
                            continue;
                        }
                        deadline->stop();
                        reader->setEnabled(false);
                        reader->deleteLater();
                        if (n == 0)
                            receive(mime, std::move(data));
                        else
                            failed();
                        return;
                    }
                });
    }
    bool start() {
        display = wl_display_connect(nullptr);
        if (!display)
            return false;
        auto registry = wl_display_get_registry(display);
        static const wl_registry_listener registries{
            [](void* ctx, wl_registry* r, uint32_t name, const char* iface, uint32_t) {
                auto self = static_cast<Monitor*>(ctx);
                if (!strcmp(iface, "wl_seat") && !self->seat)
                    self->seat = (wl_seat*)wl_registry_bind(r, name, &wl_seat_interface, 1);
                if (!strcmp(iface, "ext_data_control_manager_v1"))
                    self->manager = (ext_data_control_manager_v1*)wl_registry_bind(
                        r, name, &ext_data_control_manager_v1_interface, 1);
            },
            [](void*, wl_registry*, uint32_t) {}};
        wl_registry_add_listener(registry, &registries, this);
        wl_display_roundtrip(display);
        wl_registry_destroy(registry);
        if (!seat || !manager)
            return false;
        static const ext_data_control_offer_v1_listener offers{
            [](void* ctx, auto* offer, const char* mime) {
                static_cast<Monitor*>(ctx)->formats[offer].append(QString::fromUtf8(mime));
            }};
        static const ext_data_control_device_v1_listener events{
            [](void* ctx, auto*, auto* offer) {
                ext_data_control_offer_v1_add_listener(offer, &offers, ctx);
            },
            [](void* ctx, auto*, ext_data_control_offer_v1* offer) {
                if (!offer)
                    return;
                auto self = static_cast<Monitor*>(ctx);
                auto mime = chooseFormat(self->formats.take(offer));
                if (!mime.isEmpty())
                    self->read(offer, mime);
                ext_data_control_offer_v1_destroy(offer);
            },
            [](void* ctx, auto*) { static_cast<Monitor*>(ctx)->failed(); },
            [](void* ctx, auto*, ext_data_control_offer_v1* offer) {
                if (offer) {
                    static_cast<Monitor*>(ctx)->formats.remove(offer);
                    ext_data_control_offer_v1_destroy(offer);
                }
            }};
        device = ext_data_control_manager_v1_get_data_device(manager, seat);
        ext_data_control_device_v1_add_listener(device, &events, this);
        wl_display_flush(display);
        auto socket = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Read, this);
        connect(socket, &QSocketNotifier::activated, this, [this, socket] {
            if (wl_display_dispatch(display) < 0) {
                socket->setEnabled(false);
                failed();
            } else
                wl_display_flush(display);
        });
        return true;
    }
};
} // namespace
bool monitorWayland(QObject* owner, Capture receive, std::function<void()> failed) {
    auto m = new Monitor(owner);
    m->receive = receive;
    m->failed = failed;
    return m->start();
}
