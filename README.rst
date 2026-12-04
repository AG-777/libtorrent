.. image:: docs/img/logo-color-text.png

.. image:: https://github.com/arvidn/libtorrent/actions/workflows/windows.yml/badge.svg
    :target: https://github.com/arvidn/libtorrent/actions/workflows/windows.yml

.. image:: https://github.com/arvidn/libtorrent/actions/workflows/macos.yml/badge.svg
    :target: https://github.com/arvidn/libtorrent/actions/workflows/macos.yml

.. image:: https://github.com/arvidn/libtorrent/actions/workflows/linux.yml/badge.svg
    :target: https://github.com/arvidn/libtorrent/actions/workflows/linux.yml

.. image:: https://github.com/arvidn/libtorrent/actions/workflows/python.yml/badge.svg
    :target: https://github.com/arvidn/libtorrent/actions/workflows/python.yml

.. image:: https://oss-fuzz-build-logs.storage.googleapis.com/badges/libtorrent.svg
    :target: https://bugs.chromium.org/p/oss-fuzz/issues/list?sort=-opened&q=proj%3Alibtorrent&can=1

.. image:: https://codecov.io/github/arvidn/libtorrent/coverage.svg?branch=RC_2_0
    :target: https://codecov.io/github/arvidn/libtorrent?branch=RC_2_0&view=all#sort=missing&dir=desc

.. image:: https://www.openhub.net/p/rasterbar-libtorrent/widgets/project_thin_badge.gif
    :target: https://www.openhub.net/p/rasterbar-libtorrent

.. image:: https://bestpractices.coreinfrastructure.org/projects/3020/badge
    :target: https://bestpractices.coreinfrastructure.org/en/projects/3020

libtorrent is an open source C++ library implementing the BitTorrent protocol,
along with most popular extensions, making it suitable for real world
deployment. It is configurable to be able to fit both servers and embedded
devices.

The main goals of libtorrent are to be efficient and easy to use.

See `libtorrent.org`__ for more detailed build and usage instructions.

.. __: https://libtorrent.org

To build with boost-build, make sure boost and boost-build is installed and run:

   b2

In the libtorrent root. To build the examples, run ``b2`` in the ``examples``
directory.

See `building.html`__ for more details on how to build and which configuration
options are available. For python bindings, see `the python docs`__.

libtorrent `ABI report`_.

.. _`ABI report`: https://abi-laboratory.pro/index.php?view=timeline&l=libtorrent

libtorrent package versions in linux distributions, on repology_.

.. _repology: https://repology.org/project/libtorrent-rasterbar/versions

.. __: docs/building.rst
.. __: docs/python_binding.rst

uTP Performance & Reliability Improvements (Fork)
=================================================

This fork stays 100% BEP 29 wire-compatible with standard uTP peers while
fixing several protocol bugs, IPv6/VPN path-MTU issues, sudden disconnects,
and high-BDP throughput bottlenecks.

Socket I/O & Buffering
----------------------

* **Automatic UDP socket buffers:** When ``send_socket_buffer_size`` or
  ``recv_socket_buffer_size`` is left at ``0``, the shared UDP socket
  automatically requests ``4 MiB`` for send (falling back to ``2 MiB`` /
  ``1 MiB``) and ``512 KiB`` for receive (falling back to ``256 KiB``) instead
  of overflowing tiny OS defaults (such as 64 KiB on Windows) or introducing
  excessive local receive-side bufferbloat across many concurrent peers.
* **Batched UDP reads & bounded event turns:** ``udp_socket::read()`` drains up
  to 16 packets per call and ``session_impl::on_udp_packet()`` yields after 64
  packets so deferred ACKs and upper-layer read/write handlers flush promptly.
* **Faster Windows writable polling & packet pool:** Reduced Windows UDP
  ``poll_writable()`` retry backoff from a fixed 100 ms to 1 ms exponential
  (max 20 ms) and enlarged ``packet_slab`` cache from 10 to 512 packets with
  proportional decay.
* **Larger default uTP receive window:** Raised default ``utp_stream`` receive
  buffer capacity from ``1 MiB`` to ``8 MiB`` (on-demand allocation, with
  ``receive_buffer_size`` socket option support and reorder window clamped to
  16,384 packets).

IPv6 & Path-MTU Discovery
-------------------------

* **IPv6 Don't-Fragment support:** Added ``dont_fragment_v6``
  (``IPV6_DONTFRAG`` on Windows/BSD/macOS and ``IPV6_MTU_DISCOVER``
  ``PROBE``/``DONT`` on Linux) so IPv6 PMTU probes actually detect lower-MTU
  hops instead of silently source-fragmenting every packet.
* **Bound interface/route MTU awareness:** Propagates the OS route/interface
  MTU into ``utp_socket_manager::mtu_for_dest()`` (so VPN tunnels such as
  1280-MTU WireGuard/AmneziaWG start directly at 1252 B IPv4 / 1232 B IPv6) and
  uses RFC 8200 minimum IPv6 payload (1232 B) / 1200 B IPv4 as the initial
  floor. Listen sockets not bound to a device skip default routes in the
  lookup, so a VPN's default route cannot lower the MTU of an unrelated LAN
  socket, and retained listen sockets have their MTU re-evaluated on every
  ``reopen_network_sockets()`` (including OS IP-change notifications) instead
  of keeping the value from when they were opened.
* **Safe tail-isolated MTU probes & packet splitting:** Holds new payload
  behind an in-flight MTU probe (up to 3 failed probes, ``>= 32 B`` gap) and
  splits oversized packets cleanly on ``EMSGSIZE`` or probe timeout instead of
  relying on fragmentation or dropping the connection; ``update_mtu_limits()``
  no longer raises ``m_mtu_ceiling`` back to a failing size.
* **Accurate MTU penalties & EMSGSIZE recovery:** A timeout lowers
  ``m_mtu_ceiling`` only when the MTU probe is the oldest unacked packet; when
  an earlier packet caused the timeout, the probe is demoted to a regular
  packet and split without penalizing the ceiling. On a non-probe
  ``EMSGSIZE``, ``update_mtu_limits()`` moves ``m_mtu_floor`` to the midpoint
  between the 548 B minimum and the failed size (instead of 1 byte below it)
  and ``send_pkt()`` retries until the resized packet fits. A retransmitted
  non-tail packet that cannot be split and still hits ``EMSGSIZE`` fails the
  connection with that error.

Congestion Control, Pacing & Clocking
-------------------------------------

* **IW10 & smoother ACK clocking:** Raised initial ``m_cwnd`` from 1 MSS to
  10 MSS, sends an ACK at least every 4 ``ST_DATA`` packets (and immediately on
  gap-filling packets or the first 3 out-of-order packets, coalescing ongoing
  out-of-order SACKs to avoid upload SACK floods under burst loss), reports the
  minimum ``m_reply_micro`` across coalesced bursts, and shortened
  ``timestamp_history`` from 20 to 4 minutes.
* **Sender-side token-bucket pacing:** Paces outgoing packets at
  ``2.0x cwnd/RTT`` in slow start and ``1.25x cwnd/RTT`` in congestion
  avoidance via a 1 ms timer, with burst capacity scaled for coarse OS timers
  (such as 15.6 ms on Windows) so pacing never caps throughput.
* **High-BDP LEDBAT fixes:** Fixed ``cwnd_saturated`` starvation under pacing,
  clamped negative ``delay_factor`` at ``-1.0``, scaled linear
  ``effective_gain`` to ``cwnd / 8`` (capped at ``2 MiB/RTT``), capped
  ``m_cwnd`` at ``16 MiB``, and tuned defaults (``tick_interval=100``,
  ``utp_min_timeout=200``, ``utp_gain_factor=12000``,
  ``utp_loss_multiplier=70``).

Reliability & Disconnect Fixes
------------------------------

* **SACK length overflow fix:** Clamped SACK extension length to ``252`` bytes
  (largest 4-byte-aligned value fitting the 1-byte extension length field),
  preventing ``uint8_t`` wrap-around and stream corruption when reorder spans
  exceed 2,040 packets on high-BDP paths.
* **SACK & loss-handling fixes:** Fixed empty-SACK ``min_rtt`` corruption,
  SACK ``acked_bytes`` accumulation, ``experienced_loss()`` sequence number
  bug, ``m_cwnd_full`` stale flag clearing, and expanded per-SACK
  fast-retransmit batches from 5 to 32 packets.
* **Timeout & retry resilience:** Raised default ``utp_num_resends`` from 3 to
  5, excluded fast-retransmits from consuming timeout retry budget, kept
  ``connect_timeout()`` active while ``!m_confirmed`` (preventing >200 ms RTT
  incoming connections from dropping on handshake), reset RTO only when
  ``m_acked_seq_nr`` advances, added RACK-style head-of-line re-retransmit in
  ``parse_sack()`` (without rewinding ``m_fast_resend_seq_nr``, so packets
  already fast-retransmitted are not resent again), and updated ``m_ssthres``
  on timeout ``cwnd`` reset.
* **No zero-window retransmits:** Retransmitted and split packets refresh
  ``wnd_size`` with the current receive window instead of reusing a stale
  value or advertising ``0``.

