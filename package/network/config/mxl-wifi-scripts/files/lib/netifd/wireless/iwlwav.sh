#!/usr/bin/ucode
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 John Crispin <john@phrozen.org>

'use strict';

import * as netifd from 'wifi.netifd';
import * as iwlwav from 'wifi.iwlwav';
import * as fs from 'fs';

global.radio = ARGV[2];

const HOSTAPD = '/usr/sbin/hostapd';
const BASE_NETDEV = 'eth0_1';
const MASTER_KEY_BYTES = 16;
const POLL_MS = 100;
const POLL_COUNT = 50;

function run_file(ifname, extension) {
	return `/var/run/hostapd-${ifname}.${extension}`;
}

function hostapd_pid(ifname) {
	let pid = trim(fs.readfile(run_file(ifname, 'pid')) ?? '');

	if (!match(pid, /^[0-9]+$/))
		return null;
	if (fs.readlink(`/proc/${pid}/exe`) != fs.realpath(HOSTAPD))
		return null;

	return +pid;
}

function hostapd_wait(ifname, running) {
	for (let i = 0; i < POLL_COUNT; i++) {
		let pid = hostapd_pid(ifname);
		if (!!pid == running)
			return pid;
		sleep(POLL_MS);
	}

	return hostapd_pid(ifname);
}

function hostapd_stop(ifname) {
	let pid = hostapd_pid(ifname);
	if (!pid)
		return;

	system([ 'kill', '' + pid ]);
	if (hostapd_wait(ifname, false))
		system([ 'kill', '-KILL', '' + pid ]);
}

function netdev_exists(ifname) {
	return fs.access(`/sys/class/net/${ifname}`, 'r');
}

function bss_netdevs_delete(ifname) {
	let netdevs = filter(fs.lsdir('/sys/class/net') ?? [], (netdev) => index(netdev, ifname + '.') == 0);

	for (let netdev in netdevs)
		system([ 'iw', 'dev', netdev, 'del' ]);
}

function radio_stop(ifname) {
	hostapd_stop(ifname);
	bss_netdevs_delete(ifname);
	if (netdev_exists(ifname))
		system([ 'ip', 'link', 'set', 'dev', ifname, 'down' ]);
}

function master_netdev_add(phy, ifname) {
	if (netdev_exists(ifname))
		return true;

	return system([ 'iw', 'phy', phy, 'interface', 'add', ifname, 'type', 'managed' ]) == 0;
}

function path_device(path) {
	return split(path, '+')[0];
}

function phy_find(config) {
	for (let phy in fs.lsdir('/sys/class/ieee80211') ?? []) {
		if (config.path && path_device(iwlwav.phy_path(phy)) != path_device(config.path))
			continue;

		let info = iwlwav.phy_info(phy);
		if (index(iwlwav.info_bands(info), config.band) < 0)
			continue;

		return { name: phy, ...iwlwav.info_capabilities(info, config.band) };
	}

	return null;
}

function macaddr_base(config) {
	return config.macaddr_base ?? trim(fs.readfile(`/sys/class/net/${BASE_NETDEV}/address`) ?? '');
}

function master_key() {
	let random = fs.open('/dev/urandom', 'r');
	let key = hexenc(random.read(MASTER_KEY_BYTES));

	random.close();

	return key;
}

function radio_start(phy, config, result) {
	let ifname = result.ifname;
	let config_file = run_file(ifname, 'conf');

	if (!fs.writefile(config_file, result.config))
		return false;
	if (!master_netdev_add(phy, ifname))
		return false;
	if (system([ 'ip', 'link', 'set', 'dev', ifname, 'address', result.macaddr ]) != 0)
		return false;
	if (config.txpower != null)
		system([ 'iw', 'phy', phy, 'set', 'txpower', 'fixed', '' + (config.txpower * 100) ]);
	if (system([ HOSTAPD, '-s', '-B', '-P', run_file(ifname, 'pid'), config_file ]) != 0)
		return false;

	let pid = hostapd_wait(ifname, true);
	if (!pid)
		return false;

	netifd.add_process(HOSTAPD, pid, true, false);

	return true;
}

function setup() {
	let data = json(ARGV[3]);
	let config = data.config;

	let phy = phy_find(config);
	if (!phy) {
		netifd.setup_failed('PHY_NOT_FOUND');
		return 1;
	}

	let result = iwlwav.config_generate(data, {
		macaddr_base: macaddr_base(config),
		master_key: master_key(),
		ht_capab: phy.ht_capab,
		vht_capab: phy.vht_capab,
	});
	if (result.error) {
		netifd.setup_failed(result.error);
		return 1;
	}

	radio_stop(result.ifname);

	for (let vif in result.refused)
		netifd.bss_failed(vif.key, vif.ifname, vif.reason);

	if (!length(result.vifs)) {
		netifd.set_up();
		return 0;
	}

	if (!radio_start(phy.name, config, result)) {
		netifd.setup_failed('HOSTAPD_START_FAILED');
		return 1;
	}

	for (let vif in result.vifs)
		netifd.set_vif(vif.key, vif.ifname);
	netifd.set_up();

	return 0;
}

function teardown() {
	let ifname = iwlwav.radio_ifname(json(ARGV[3]).config.band);
	if (!ifname)
		return 1;

	radio_stop(ifname);

	return 0;
}

function dump() {
	printf('%J\n', iwlwav.options);

	return 0;
}

const operations = { dump, setup, teardown };

exit(operations[ARGV[1]]?.() ?? 1);
