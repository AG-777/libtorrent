/*

Copyright (c) 2018, Arvid Norberg, Magnus Jonsson
Copyright (c) 2018, 2020, Arvid Norberg
Copyright (c) 2022, Alden Torres
All rights reserved.

You may use, distribute and modify this code under the terms of the BSD license,
see LICENSE file.
*/

#ifndef TORRENT_SET_SOCKET_BUFFER_HPP
#define TORRENT_SET_SOCKET_BUFFER_HPP

#include "libtorrent/aux_/session_settings.hpp"
#include "libtorrent/error_code.hpp"

namespace libtorrent::aux {

	template <class Socket>
	void set_socket_buffer_size(Socket& s, session_settings const& sett, error_code& ec)
	{
#ifdef TCP_NOTSENT_LOWAT
		int const not_sent_low_watermark = sett.get_int(settings_pack::send_not_sent_low_watermark);
		if (not_sent_low_watermark)
		{
			error_code ignore;
			s.set_option(tcp_notsent_lowat(not_sent_low_watermark), ignore);
		}
#endif
		int const snd_size = sett.get_int(settings_pack::send_socket_buffer_size);
		if (snd_size)
		{
			typename Socket::send_buffer_size prev_option;
			s.get_option(prev_option, ec);
			if (!ec && prev_option.value() != snd_size)
			{
				typename Socket::send_buffer_size option(snd_size);
				s.set_option(option, ec);
				if (ec)
				{
					// restore previous value
					s.set_option(prev_option, ec);
					return;
				}
			}
		}
		int const recv_size = sett.get_int(settings_pack::recv_socket_buffer_size);
		if (recv_size)
		{
			typename Socket::receive_buffer_size prev_option;
			s.get_option(prev_option, ec);
			if (!ec && prev_option.value() != recv_size)
			{
				typename Socket::receive_buffer_size option(recv_size);
				s.set_option(option, ec);
				if (ec)
				{
					// restore previous value
					s.set_option(prev_option, ec);
					return;
				}
			}
		}
	}

	template <class Socket>
	void set_udp_socket_buffer_size(Socket& s, session_settings const& sett, error_code& ec)
	{
		set_socket_buffer_size(s, sett, ec);

		// All uTP peers, DHT, and UDP trackers share this single UDP socket,
		// and OS defaults (e.g. 64 KiB on Windows) overflow easily under load.
		// Unlike TCP (which auto-tunes when left at 0), UDP needs an explicit
		// buffer size when the user leaves the setting at 0 (system default).
		// Keep the receive buffer bounded (512 KiB: ~14 ms at 300 Mbps, ~4 ms
		// at 1 Gbps) so local OS queuing stays well below utp_target_delay
		// (100 ms) and avoids synchronized burst-loss oscillation across many
		// concurrent uTP peers, while keeping a larger send buffer (4 MiB) for
		// high-BDP upload bursts.
		constexpr int default_udp_send_buf_sizes[] = { 4 * 1024 * 1024, 2 * 1024 * 1024, 1024 * 1024 };
		constexpr int default_udp_recv_buf_sizes[] = { 512 * 1024, 256 * 1024 };

		if (sett.get_int(settings_pack::send_socket_buffer_size) == 0)
		{
			error_code ignore;
			typename Socket::send_buffer_size cur;
			s.get_option(cur, ignore);
			if (!ignore && cur.value() < default_udp_send_buf_sizes[0])
			{
				for (int const sz : default_udp_send_buf_sizes)
				{
					if (cur.value() >= sz) break;
					ignore.clear();
					s.set_option(typename Socket::send_buffer_size(sz), ignore);
					if (!ignore) break;
				}
			}
		}

		if (sett.get_int(settings_pack::recv_socket_buffer_size) == 0)
		{
			error_code ignore;
			typename Socket::receive_buffer_size cur;
			s.get_option(cur, ignore);
			if (!ignore && cur.value() < default_udp_recv_buf_sizes[0])
			{
				for (int const sz : default_udp_recv_buf_sizes)
				{
					if (cur.value() >= sz) break;
					ignore.clear();
					s.set_option(typename Socket::receive_buffer_size(sz), ignore);
					if (!ignore) break;
				}
			}
		}
	}

}

#endif
