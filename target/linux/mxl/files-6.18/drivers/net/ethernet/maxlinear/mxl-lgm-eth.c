// SPDX-License-Identifier: GPL-2.0-only
/*
 * MaxLinear Lightning Mountain CPU port Ethernet driver
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#include <linux/bitfield.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/dsa/mxl_pmac.h>
#include <linux/etherdevice.h>
#include <linux/ethtool.h>
#include <linux/if_vlan.h>
#include <linux/iopoll.h>
#include <linux/ip.h>
#include <linux/ipv6.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/of.h>
#include <linux/of_net.h>
#include <linux/platform_device.h>
#include <linux/tcp.h>
#include <linux/udp.h>
#include <net/dsa.h>
#include <net/dst_metadata.h>
#include <net/netdev_queues.h>
#include <net/page_pool/helpers.h>

#define MXL_LGM_ETH_DRV_NAME		"mxl-lgm-eth"

#define MXL_LGM_ETH_DESC_DW0_SUBIF	GENMASK(15, 0)
#define MXL_LGM_ETH_DESC_DW1_PORT	GENMASK(11, 4)
#define MXL_LGM_ETH_DESC_DW1_COLOR	GENMASK(13, 12)
#define MXL_LGM_ETH_DESC_COLOR_GREEN	1
#define MXL_LGM_ETH_DESC_DW1_PMAC_HDR	BIT(29)
#define MXL_LGM_ETH_DESC_META_DW0	0
#define MXL_LGM_ETH_DESC_META_DW1	1
#define MXL_LGM_ETH_DESC_META_WORDS	2

#define MXL_LGM_ETH_PMAC_PORT		1
#define MXL_LGM_ETH_PMAC_HDR_LEN	16
#define MXL_LGM_ETH_PMAC_HDR0_CSUM	BIT(7)
#define MXL_LGM_ETH_PMAC_HDR0_IP_OFFSET	GENMASK(6, 0)
#define MXL_LGM_ETH_PMAC_HDR1_IP_LEN	GENMASK(7, 3)
#define MXL_LGM_ETH_PMAC_HDR1_CSUM_TYPE	GENMASK(2, 0)
#define MXL_LGM_ETH_SWITCH_PORTS	16
#define MXL_LGM_ETH_MAX_QUEUES		4

#define MXL_LGM_ETH_TX_RING_SIZE	256
#define MXL_LGM_ETH_TX_STOP_THRESH	1
#define MXL_LGM_ETH_TX_WAKE_THRESH	(MXL_LGM_ETH_TX_RING_SIZE / 4)
#define MXL_LGM_ETH_TX_FLUSH_SLEEP_US	1000
#define MXL_LGM_ETH_TX_FLUSH_TIMEOUT_US	100000

#define MXL_LGM_ETH_RX_RING_SIZE	256
#define MXL_LGM_ETH_RX_HEADROOM		NET_SKB_PAD
#define MXL_LGM_ETH_RX_BUF_LEN		2048
#define MXL_LGM_ETH_RX_PAGE_USE						\
	(SKB_DATA_ALIGN(MXL_LGM_ETH_RX_HEADROOM + MXL_LGM_ETH_RX_BUF_LEN) + \
	 SKB_DATA_ALIGN(sizeof(struct skb_shared_info)))

#define MXL_LGM_ETH_MAX_MTU						\
	(MXL_LGM_ETH_RX_BUF_LEN - VLAN_ETH_HLEN - VLAN_HLEN - ETH_FCS_LEN)

struct mxl_lgm_eth;
struct mxl_lgm_eth_txq;
struct mxl_lgm_eth_rxq;

struct mxl_lgm_eth_tx_buf {
	struct mxl_lgm_eth_txq *txq;
	struct sk_buff *skb;
	dma_addr_t addr;
	unsigned int len;
};

struct mxl_lgm_eth_txq {
	struct mxl_lgm_eth *priv;
	struct dma_chan *chan;
	struct device *dma_dev;
	unsigned int index;
	unsigned int head;
	unsigned int tail;
	struct mxl_lgm_eth_tx_buf buf[MXL_LGM_ETH_TX_RING_SIZE];
};

struct mxl_lgm_eth_rx_buf {
	struct mxl_lgm_eth_rxq *rxq;
	struct dma_async_tx_descriptor *desc;
	struct page *page;
	unsigned int len;
	u32 dw1;
	bool valid;
	bool ready;
};

struct mxl_lgm_eth_rxq {
	struct mxl_lgm_eth *priv;
	struct dma_chan *chan;
	struct device *dma_dev;
	struct page_pool *pool;
	struct napi_struct napi;
	unsigned int head;
	unsigned int next;
	bool running;
	struct mxl_lgm_eth_rx_buf buf[MXL_LGM_ETH_RX_RING_SIZE];
};

struct mxl_lgm_eth {
	struct net_device *ndev;
	unsigned int num_txq;
	unsigned int num_rxq;
	struct mxl_lgm_eth_txq txq[MXL_LGM_ETH_MAX_QUEUES];
	struct mxl_lgm_eth_rxq rxq[MXL_LGM_ETH_MAX_QUEUES];
	struct metadata_dst *port_dst[MXL_LGM_ETH_SWITCH_PORTS];
};

static bool mxl_lgm_eth_uses_pmac_tag(const struct net_device *ndev)
{
#if IS_ENABLED(CONFIG_NET_DSA)
	return netdev_uses_dsa(ndev) &&
	       ndev->dsa_ptr->tag_ops->proto == DSA_TAG_PROTO_MXL_PMAC;
#else
	return false;
#endif
}

static u32 mxl_lgm_eth_tx_tag_pop(struct sk_buff *skb)
{
	unsigned int port = mxl_pmac_tag_port_get(skb->data);

	__skb_pull(skb, MXL_PMAC_TAG_LEN);

	return FIELD_PREP(MXL_LGM_ETH_DESC_DW0_SUBIF, port);
}

enum mxl_lgm_eth_csum_type {
	MXL_LGM_ETH_CSUM_TCP_IPV4,
	MXL_LGM_ETH_CSUM_UDP_IPV4,
	MXL_LGM_ETH_CSUM_TCP_IPV6,
	MXL_LGM_ETH_CSUM_UDP_IPV6,
};

static int mxl_lgm_eth_tx_csum_type(const struct sk_buff *skb,
				    unsigned int ip_len)
{
	bool udp;

	if (skb->encapsulation)
		return -EOPNOTSUPP;

	switch (skb->csum_offset) {
	case offsetof(struct tcphdr, check):
		udp = false;
		break;
	case offsetof(struct udphdr, check):
		udp = true;
		break;
	default:
		return -EOPNOTSUPP;
	}

	switch (ip_hdr(skb)->version) {
	case 4:
		return udp ? MXL_LGM_ETH_CSUM_UDP_IPV4 :
			     MXL_LGM_ETH_CSUM_TCP_IPV4;
	case 6:
		if (ip_len != sizeof(struct ipv6hdr))
			return -EOPNOTSUPP;

		return udp ? MXL_LGM_ETH_CSUM_UDP_IPV6 :
			     MXL_LGM_ETH_CSUM_TCP_IPV6;
	default:
		return -EOPNOTSUPP;
	}
}

static int mxl_lgm_eth_tx_csum(struct sk_buff *skb, u32 *dw1)
{
	unsigned int ip_offset, ip_len;
	int type;
	u8 *hdr;

	if (skb->ip_summed != CHECKSUM_PARTIAL)
		return 0;

	ip_offset = skb_network_offset(skb);
	ip_len = skb_checksum_start_offset(skb) - ip_offset;
	type = mxl_lgm_eth_tx_csum_type(skb, ip_len);

	if (type < 0 || skb->len < ETH_ZLEN || ip_offset % 2 || ip_len % 4 ||
	    !FIELD_FIT(MXL_LGM_ETH_PMAC_HDR0_IP_OFFSET, ip_offset / 2) ||
	    !FIELD_FIT(MXL_LGM_ETH_PMAC_HDR1_IP_LEN, ip_len / 4))
		return skb_checksum_help(skb);

	if (skb_cow_head(skb, MXL_LGM_ETH_PMAC_HDR_LEN))
		return -ENOMEM;

	hdr = __skb_push(skb, MXL_LGM_ETH_PMAC_HDR_LEN);
	memset(hdr, 0, MXL_LGM_ETH_PMAC_HDR_LEN);
	hdr[0] = MXL_LGM_ETH_PMAC_HDR0_CSUM |
		 FIELD_PREP(MXL_LGM_ETH_PMAC_HDR0_IP_OFFSET, ip_offset / 2);
	hdr[1] = FIELD_PREP(MXL_LGM_ETH_PMAC_HDR1_IP_LEN, ip_len / 4) |
		 FIELD_PREP(MXL_LGM_ETH_PMAC_HDR1_CSUM_TYPE, type);
	*dw1 |= MXL_LGM_ETH_DESC_DW1_PMAC_HDR;

	return 0;
}

static int mxl_lgm_eth_desc_meta_set(struct dma_async_tx_descriptor *desc,
				     u32 dw0, u32 dw1)
{
	size_t payload_len, max_len;
	u32 *meta;

	meta = dmaengine_desc_get_metadata_ptr(desc, &payload_len, &max_len);
	if (IS_ERR(meta))
		return PTR_ERR(meta);

	if (max_len < MXL_LGM_ETH_DESC_META_WORDS * sizeof(*meta))
		return -EINVAL;

	meta[MXL_LGM_ETH_DESC_META_DW0] = dw0;
	meta[MXL_LGM_ETH_DESC_META_DW1] = dw1;

	return dmaengine_desc_set_metadata_len(desc, MXL_LGM_ETH_DESC_META_WORDS *
					       sizeof(*meta));
}

static unsigned int mxl_lgm_eth_tx_avail(const struct mxl_lgm_eth_txq *txq)
{
	return MXL_LGM_ETH_TX_RING_SIZE -
	       (txq->head - READ_ONCE(txq->tail));
}

static void mxl_lgm_eth_tx_done(void *param,
				const struct dmaengine_result *result)
{
	struct mxl_lgm_eth_tx_buf *buf = param;
	struct mxl_lgm_eth_txq *txq = buf->txq;
	struct net_device *ndev = txq->priv->ndev;
	struct netdev_queue *nq = netdev_get_tx_queue(ndev, txq->index);
	unsigned int len = buf->len;

	dma_unmap_single(txq->dma_dev, buf->addr, len, DMA_TO_DEVICE);
	dev_consume_skb_any(buf->skb);
	buf->skb = NULL;

	if (result->result == DMA_TRANS_NOERROR)
		dev_sw_netstats_tx_add(ndev, 1, len);
	else
		DEV_STATS_INC(ndev, tx_errors);

	WRITE_ONCE(txq->tail, txq->tail + 1);
	netif_txq_completed_wake(nq, 1, len, mxl_lgm_eth_tx_avail(txq),
				 MXL_LGM_ETH_TX_WAKE_THRESH);
}

static netdev_tx_t mxl_lgm_eth_start_xmit(struct sk_buff *skb,
					  struct net_device *ndev)
{
	struct mxl_lgm_eth *priv = netdev_priv(ndev);
	unsigned int q = skb_get_queue_mapping(skb);
	struct netdev_queue *nq = netdev_get_tx_queue(ndev, q);
	struct mxl_lgm_eth_txq *txq = &priv->txq[q];
	struct mxl_lgm_eth_tx_buf *buf;
	struct dma_async_tx_descriptor *desc;
	u32 dw1 = FIELD_PREP(MXL_LGM_ETH_DESC_DW1_PORT, MXL_LGM_ETH_PMAC_PORT) |
		  FIELD_PREP(MXL_LGM_ETH_DESC_DW1_COLOR,
			     MXL_LGM_ETH_DESC_COLOR_GREEN);
	u32 dw0 = 0;

	buf = &txq->buf[txq->head % MXL_LGM_ETH_TX_RING_SIZE];

	if (mxl_lgm_eth_uses_pmac_tag(ndev)) {
		if (skb->len < MXL_PMAC_TAG_LEN + ETH_HLEN ||
		    !mxl_pmac_tag_valid(skb->data))
			goto err_drop;

		dw0 = mxl_lgm_eth_tx_tag_pop(skb);
	}

	if (mxl_lgm_eth_tx_csum(skb, &dw1))
		goto err_drop;

	if (skb_put_padto(skb, ETH_ZLEN)) {
		skb = NULL;
		goto err_drop;
	}

	buf->len = skb->len;
	buf->addr = dma_map_single(txq->dma_dev, skb->data, buf->len,
				   DMA_TO_DEVICE);
	if (dma_mapping_error(txq->dma_dev, buf->addr))
		goto err_drop;

	desc = dmaengine_prep_slave_single(txq->chan, buf->addr, buf->len,
					   DMA_MEM_TO_DEV,
					   DMA_PREP_INTERRUPT | DMA_CTRL_ACK);
	if (!desc)
		goto err_unmap;

	if (mxl_lgm_eth_desc_meta_set(desc, dw0, dw1))
		goto err_unmap;

	desc->callback_result = mxl_lgm_eth_tx_done;
	desc->callback_param = buf;
	buf->txq = txq;
	buf->skb = skb;

	if (dma_submit_error(dmaengine_submit(desc))) {
		buf->skb = NULL;
		goto err_unmap;
	}

	netdev_tx_sent_queue(nq, buf->len);
	txq->head++;

	netif_txq_maybe_stop(nq, mxl_lgm_eth_tx_avail(txq),
			     MXL_LGM_ETH_TX_STOP_THRESH,
			     MXL_LGM_ETH_TX_WAKE_THRESH);

	if (!netdev_xmit_more() || netif_xmit_stopped(nq))
		dma_async_issue_pending(txq->chan);

	return NETDEV_TX_OK;

err_unmap:
	dma_unmap_single(txq->dma_dev, buf->addr, buf->len, DMA_TO_DEVICE);
err_drop:
	dev_kfree_skb_any(skb);
	DEV_STATS_INC(ndev, tx_dropped);

	if (!netdev_xmit_more())
		dma_async_issue_pending(txq->chan);

	return NETDEV_TX_OK;
}

static void mxl_lgm_eth_rx_port_set(struct mxl_lgm_eth *priv,
				    struct sk_buff *skb, u32 dw1)
{
	unsigned int port = FIELD_GET(MXL_LGM_ETH_DESC_DW1_PORT, dw1);

	if (!mxl_lgm_eth_uses_pmac_tag(priv->ndev))
		return;

	if (port >= MXL_LGM_ETH_SWITCH_PORTS)
		return;

	skb_dst_set_noref(skb, &priv->port_dst[port]->dst);
}

static void mxl_lgm_eth_rx_done(void *param,
				const struct dmaengine_result *result);

static int mxl_lgm_eth_rx_submit(struct mxl_lgm_eth_rxq *rxq)
{
	struct mxl_lgm_eth_rx_buf *buf;
	struct dma_async_tx_descriptor *desc;
	struct page *page;
	dma_addr_t addr;

	buf = &rxq->buf[rxq->head % MXL_LGM_ETH_RX_RING_SIZE];

	page = page_pool_dev_alloc_pages(rxq->pool);
	if (!page)
		return -ENOMEM;

	addr = page_pool_get_dma_addr(page) + MXL_LGM_ETH_RX_HEADROOM;
	desc = dmaengine_prep_slave_single(rxq->chan, addr,
					   MXL_LGM_ETH_RX_BUF_LEN,
					   DMA_DEV_TO_MEM,
					   DMA_PREP_INTERRUPT | DMA_CTRL_ACK);
	if (!desc)
		goto err_put;

	if (mxl_lgm_eth_desc_meta_set(desc, 0,
				      FIELD_PREP(MXL_LGM_ETH_DESC_DW1_PORT,
						 MXL_LGM_ETH_PMAC_PORT)))
		goto err_put;

	desc->callback_result = mxl_lgm_eth_rx_done;
	desc->callback_param = buf;
	buf->rxq = rxq;
	buf->desc = desc;
	buf->page = page;
	buf->ready = false;

	if (dma_submit_error(dmaengine_submit(desc))) {
		buf->page = NULL;
		goto err_put;
	}

	rxq->head++;

	return 0;

err_put:
	page_pool_put_full_page(rxq->pool, page, false);

	return -ENOMEM;
}

static u32 mxl_lgm_eth_rx_dw1_get(struct dma_async_tx_descriptor *desc)
{
	size_t payload_len, max_len;
	u32 *meta;

	meta = dmaengine_desc_get_metadata_ptr(desc, &payload_len, &max_len);
	if (IS_ERR(meta) ||
	    max_len < MXL_LGM_ETH_DESC_META_WORDS * sizeof(*meta))
		return 0;

	return meta[MXL_LGM_ETH_DESC_META_DW1];
}

static void mxl_lgm_eth_rx_deliver(struct mxl_lgm_eth_rxq *rxq,
				   struct page *page, unsigned int len,
				   u32 dw1)
{
	struct net_device *ndev = rxq->priv->ndev;
	struct sk_buff *skb;

	page_pool_dma_sync_for_cpu(rxq->pool, page, 0, len);

	skb = napi_build_skb(page_address(page), PAGE_SIZE);
	if (!skb) {
		page_pool_put_full_page(rxq->pool, page, false);
		DEV_STATS_INC(ndev, rx_dropped);
		return;
	}

	skb_reserve(skb, MXL_LGM_ETH_RX_HEADROOM);
	skb_put(skb, len);
	skb_mark_for_recycle(skb);
	skb->protocol = eth_type_trans(skb, ndev);
	mxl_lgm_eth_rx_port_set(rxq->priv, skb, dw1);

	dev_sw_netstats_rx_add(ndev, len);
	napi_gro_receive(&rxq->napi, skb);
}

static void mxl_lgm_eth_rx_done(void *param,
				const struct dmaengine_result *result)
{
	struct mxl_lgm_eth_rx_buf *buf = param;
	struct mxl_lgm_eth_rxq *rxq = buf->rxq;

	buf->len = MXL_LGM_ETH_RX_BUF_LEN - result->residue;
	buf->dw1 = mxl_lgm_eth_rx_dw1_get(buf->desc);
	buf->valid = result->result == DMA_TRANS_NOERROR &&
		     buf->len >= ETH_HLEN;
	smp_store_release(&buf->ready, true);

	napi_schedule(&rxq->napi);
}

static int mxl_lgm_eth_poll(struct napi_struct *napi, int budget)
{
	struct mxl_lgm_eth_rxq *rxq = container_of(napi, struct mxl_lgm_eth_rxq,
						   napi);
	struct net_device *ndev = rxq->priv->ndev;
	struct mxl_lgm_eth_rx_buf *buf;
	bool refilled = false;
	struct page *page;
	int done = 0;

	while (done < budget) {
		buf = &rxq->buf[rxq->next % MXL_LGM_ETH_RX_RING_SIZE];
		if (!smp_load_acquire(&buf->ready))
			break;

		page = buf->page;
		buf->page = NULL;
		buf->ready = false;
		rxq->next++;
		done++;

		if (buf->valid) {
			mxl_lgm_eth_rx_deliver(rxq, page, buf->len, buf->dw1);
		} else {
			DEV_STATS_INC(ndev, rx_length_errors);
			page_pool_put_full_page(rxq->pool, page, true);
		}
	}

	while (READ_ONCE(rxq->running) &&
	       rxq->head - rxq->next < MXL_LGM_ETH_RX_RING_SIZE) {
		if (mxl_lgm_eth_rx_submit(rxq)) {
			DEV_STATS_INC(ndev, rx_dropped);
			break;
		}

		refilled = true;
	}

	if (refilled)
		dma_async_issue_pending(rxq->chan);

	if (done < budget)
		napi_complete_done(napi, done);

	return done;
}

static int mxl_lgm_eth_rxq_pool_create(struct mxl_lgm_eth_rxq *rxq)
{
	struct page_pool_params params = {
		.flags = PP_FLAG_DMA_MAP | PP_FLAG_DMA_SYNC_DEV,
		.pool_size = MXL_LGM_ETH_RX_RING_SIZE,
		.nid = NUMA_NO_NODE,
		.dev = rxq->dma_dev,
		.napi = &rxq->napi,
		.dma_dir = DMA_FROM_DEVICE,
		.offset = MXL_LGM_ETH_RX_HEADROOM,
		.max_len = MXL_LGM_ETH_RX_BUF_LEN,
		.netdev = rxq->priv->ndev,
	};

	rxq->pool = page_pool_create(&params);

	return PTR_ERR_OR_ZERO(rxq->pool);
}

static void mxl_lgm_eth_rxq_drain(struct mxl_lgm_eth_rxq *rxq)
{
	unsigned int i;

	for (i = 0; i < MXL_LGM_ETH_RX_RING_SIZE; i++) {
		rxq->buf[i].ready = false;
		if (!rxq->buf[i].page)
			continue;

		page_pool_put_full_page(rxq->pool, rxq->buf[i].page, false);
		rxq->buf[i].page = NULL;
	}

	page_pool_destroy(rxq->pool);
	rxq->pool = NULL;
}

static int mxl_lgm_eth_rxq_stop(struct mxl_lgm_eth_rxq *rxq)
{
	int ret;

	WRITE_ONCE(rxq->running, false);
	napi_synchronize(&rxq->napi);

	ret = dmaengine_terminate_sync(rxq->chan);
	napi_disable(&rxq->napi);
	if (ret)
		netdev_err(rxq->priv->ndev,
			   "failed to stop DMA channel %s: %d\n",
			   dma_chan_name(rxq->chan), ret);

	mxl_lgm_eth_rxq_drain(rxq);

	return ret;
}

static int mxl_lgm_eth_rxq_start(struct mxl_lgm_eth_rxq *rxq)
{
	unsigned int i;
	int ret;

	ret = mxl_lgm_eth_rxq_pool_create(rxq);
	if (ret)
		return ret;

	rxq->head = 0;
	rxq->next = 0;
	WRITE_ONCE(rxq->running, true);
	napi_enable(&rxq->napi);

	for (i = 0; i < MXL_LGM_ETH_RX_RING_SIZE; i++) {
		ret = mxl_lgm_eth_rx_submit(rxq);
		if (ret)
			goto err_stop;
	}

	dma_async_issue_pending(rxq->chan);

	return 0;

err_stop:
	mxl_lgm_eth_rxq_stop(rxq);

	return ret;
}

static void mxl_lgm_eth_txq_drain(struct mxl_lgm_eth_txq *txq)
{
	struct mxl_lgm_eth_tx_buf *buf;
	unsigned int i;

	for (i = 0; i < MXL_LGM_ETH_TX_RING_SIZE; i++) {
		buf = &txq->buf[i];
		if (!buf->skb)
			continue;

		dma_unmap_single(txq->dma_dev, buf->addr, buf->len,
				 DMA_TO_DEVICE);
		dev_kfree_skb_any(buf->skb);
		buf->skb = NULL;
	}

	netdev_tx_reset_queue(netdev_get_tx_queue(txq->priv->ndev,
						  txq->index));
}

static void mxl_lgm_eth_txq_stop(struct mxl_lgm_eth_txq *txq)
{
	struct net_device *ndev = txq->priv->ndev;
	unsigned int tail;
	int ret;

	if (read_poll_timeout(READ_ONCE, tail, tail == txq->head,
			      MXL_LGM_ETH_TX_FLUSH_SLEEP_US,
			      MXL_LGM_ETH_TX_FLUSH_TIMEOUT_US, false, txq->tail))
		netdev_warn(ndev, "TX queue %u not empty at stop\n",
			    txq->index);

	ret = dmaengine_terminate_sync(txq->chan);
	if (ret)
		netdev_err(ndev, "failed to stop DMA channel %s: %d\n",
			   dma_chan_name(txq->chan), ret);

	mxl_lgm_eth_txq_drain(txq);
}

static int mxl_lgm_eth_stop(struct net_device *ndev)
{
	struct mxl_lgm_eth *priv = netdev_priv(ndev);
	unsigned int i;

	netif_tx_disable(ndev);

	for (i = 0; i < priv->num_rxq; i++)
		mxl_lgm_eth_rxq_stop(&priv->rxq[i]);

	for (i = 0; i < priv->num_txq; i++)
		mxl_lgm_eth_txq_stop(&priv->txq[i]);

	netif_carrier_off(ndev);

	return 0;
}

static int mxl_lgm_eth_open(struct net_device *ndev)
{
	struct mxl_lgm_eth *priv = netdev_priv(ndev);
	unsigned int i;
	int ret;

	for (i = 0; i < priv->num_txq; i++) {
		priv->txq[i].head = 0;
		priv->txq[i].tail = 0;
	}

	for (i = 0; i < priv->num_rxq; i++) {
		ret = mxl_lgm_eth_rxq_start(&priv->rxq[i]);
		if (ret)
			goto err_stop;
	}

	netif_carrier_on(ndev);
	netif_tx_start_all_queues(ndev);

	return 0;

err_stop:
	while (i--)
		mxl_lgm_eth_rxq_stop(&priv->rxq[i]);

	return ret;
}

static const struct net_device_ops mxl_lgm_eth_netdev_ops = {
	.ndo_open = mxl_lgm_eth_open,
	.ndo_stop = mxl_lgm_eth_stop,
	.ndo_start_xmit = mxl_lgm_eth_start_xmit,
	.ndo_get_stats64 = dev_get_tstats64,
	.ndo_set_mac_address = eth_mac_addr,
	.ndo_validate_addr = eth_validate_addr,
};

static void mxl_lgm_eth_get_drvinfo(struct net_device *ndev,
				    struct ethtool_drvinfo *info)
{
	strscpy(info->driver, MXL_LGM_ETH_DRV_NAME, sizeof(info->driver));
	strscpy(info->bus_info, dev_name(ndev->dev.parent),
		sizeof(info->bus_info));
}

static const struct ethtool_ops mxl_lgm_eth_ethtool_ops = {
	.get_drvinfo = mxl_lgm_eth_get_drvinfo,
	.get_link = ethtool_op_get_link,
	.get_ts_info = ethtool_op_get_ts_info,
};

static unsigned int mxl_lgm_eth_chan_count(struct device *dev,
					   const char *prefix)
{
	char name[8];
	unsigned int n;

	for (n = 0; n < MXL_LGM_ETH_MAX_QUEUES; n++) {
		snprintf(name, sizeof(name), "%s%u", prefix, n);
		if (of_property_match_string(dev->of_node, "dma-names",
					     name) < 0)
			break;
	}

	return n;
}

static struct dma_chan *mxl_lgm_eth_chan_get(struct device *dev,
					     const char *prefix,
					     unsigned int index)
{
	struct dma_chan *chan;
	char name[8];

	snprintf(name, sizeof(name), "%s%u", prefix, index);

	chan = devm_dma_request_chan(dev, name);
	if (IS_ERR(chan))
		dev_err_probe(dev, PTR_ERR(chan),
			      "failed to get the %s DMA channel\n", name);

	return chan;
}

static int mxl_lgm_eth_queues_get(struct device *dev,
				  struct mxl_lgm_eth *priv)
{
	struct dma_chan *chan;
	unsigned int i;

	for (i = 0; i < priv->num_txq; i++) {
		chan = mxl_lgm_eth_chan_get(dev, "tx", i);
		if (IS_ERR(chan))
			return PTR_ERR(chan);

		priv->txq[i].priv = priv;
		priv->txq[i].index = i;
		priv->txq[i].chan = chan;
		priv->txq[i].dma_dev = dmaengine_get_dma_device(chan);
	}

	for (i = 0; i < priv->num_rxq; i++) {
		chan = mxl_lgm_eth_chan_get(dev, "rx", i);
		if (IS_ERR(chan))
			return PTR_ERR(chan);

		priv->rxq[i].priv = priv;
		priv->rxq[i].chan = chan;
		priv->rxq[i].dma_dev = dmaengine_get_dma_device(chan);
		netif_napi_add(priv->ndev, &priv->rxq[i].napi,
			       mxl_lgm_eth_poll);
	}

	return 0;
}

static void mxl_lgm_eth_port_dst_free(void *data)
{
	struct mxl_lgm_eth *priv = data;
	unsigned int port;

	for (port = 0; port < MXL_LGM_ETH_SWITCH_PORTS; port++)
		metadata_dst_free(priv->port_dst[port]);
}

static int mxl_lgm_eth_port_dst_alloc(struct device *dev,
				      struct mxl_lgm_eth *priv)
{
	struct metadata_dst *dst;
	unsigned int port;

	for (port = 0; port < MXL_LGM_ETH_SWITCH_PORTS; port++) {
		dst = metadata_dst_alloc(0, METADATA_HW_PORT_MUX, GFP_KERNEL);
		if (!dst)
			goto err_free;

		dst->u.port_info.port_id = port;
		priv->port_dst[port] = dst;
	}

	return devm_add_action_or_reset(dev, mxl_lgm_eth_port_dst_free, priv);

err_free:
	while (port--)
		metadata_dst_free(priv->port_dst[port]);

	return -ENOMEM;
}

static int mxl_lgm_eth_probe(struct platform_device *pdev)
{
	unsigned int num_txq, num_rxq;
	struct device *dev = &pdev->dev;
	struct clk_bulk_data *clks;
	struct mxl_lgm_eth *priv;
	struct net_device *ndev;
	int ret;

	BUILD_BUG_ON(MXL_LGM_ETH_RX_PAGE_USE > PAGE_SIZE);

	num_txq = mxl_lgm_eth_chan_count(dev, "tx");
	num_rxq = mxl_lgm_eth_chan_count(dev, "rx");
	if (!num_txq || !num_rxq)
		return dev_err_probe(dev, -EINVAL,
				     "the node needs tx0 and rx0 DMA channels\n");

	ndev = devm_alloc_etherdev_mqs(dev, sizeof(*priv), num_txq, num_rxq);
	if (!ndev)
		return -ENOMEM;

	SET_NETDEV_DEV(ndev, dev);
	priv = netdev_priv(ndev);
	priv->ndev = ndev;
	priv->num_txq = num_txq;
	priv->num_rxq = num_rxq;

	ret = devm_clk_bulk_get_all_enabled(dev, &clks);
	if (ret < 0)
		return dev_err_probe(dev, ret, "failed to enable the clocks\n");

	ret = mxl_lgm_eth_queues_get(dev, priv);
	if (ret)
		return ret;

	ret = mxl_lgm_eth_port_dst_alloc(dev, priv);
	if (ret)
		return ret;

	ret = of_get_ethdev_address(dev->of_node, ndev);
	if (ret == -EPROBE_DEFER)
		return ret;
	if (ret)
		eth_hw_addr_random(ndev);

	ndev->netdev_ops = &mxl_lgm_eth_netdev_ops;
	ndev->ethtool_ops = &mxl_lgm_eth_ethtool_ops;
	ndev->min_mtu = ETH_MIN_MTU;
	ndev->max_mtu = MXL_LGM_ETH_MAX_MTU;
	ndev->hw_features = NETIF_F_IP_CSUM | NETIF_F_IPV6_CSUM;
	ndev->features |= ndev->hw_features;
	ndev->vlan_features |= ndev->hw_features;
	ndev->needed_headroom += MXL_LGM_ETH_PMAC_HDR_LEN;
	ndev->pcpu_stat_type = NETDEV_PCPU_STAT_TSTATS;

	return devm_register_netdev(dev, ndev);
}

static const struct of_device_id mxl_lgm_eth_of_match[] = {
	{ .compatible = "maxlinear,lgm-eth" },
	{ }
};
MODULE_DEVICE_TABLE(of, mxl_lgm_eth_of_match);

static struct platform_driver mxl_lgm_eth_driver = {
	.probe = mxl_lgm_eth_probe,
	.driver = {
		.name = MXL_LGM_ETH_DRV_NAME,
		.of_match_table = mxl_lgm_eth_of_match,
	},
};
module_platform_driver(mxl_lgm_eth_driver);

MODULE_AUTHOR("John Crispin <john@phrozen.org>");
MODULE_DESCRIPTION("MaxLinear Lightning Mountain CPU port Ethernet driver");
MODULE_LICENSE("GPL");
