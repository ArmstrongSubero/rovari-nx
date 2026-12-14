/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_usbhost.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB host controller driver for the BIO host sockets.
 *
 * BIO core 3 runs up to three USB host sockets (bao1x_usbports.c, the
 * Dabao SDK's bio_usbports.c). Each socket is a root hub port of its own,
 * with one device on it at low or full speed, and the ports run at once.
 * The core owns the timing on the wire, the start of frame and the keep
 * alive, so interrupts and scheduling here only stretch the gaps between
 * transactions.
 *
 * There is no interrupt for attach and detach. A kernel thread reads the
 * line state of each port every 100 ms, and every tick it polls the
 * interrupt endpoints that have an asynchronous transfer waiting, at each
 * endpoint's own interval. Transfers from the class drivers run in their
 * own threads; the BIO core takes one transaction at a time, so each
 * transaction is made under a lock and NAK waits are made outside it.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <errno.h>
#include <debug.h>
#include <syslog.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include <nuttx/arch.h>
#include <nuttx/clock.h>
#include <nuttx/kmalloc.h>
#include <nuttx/kthread.h>
#include <nuttx/mutex.h>
#include <nuttx/semaphore.h>
#include <nuttx/signal.h>
#include <nuttx/usb/usb.h>
#include <nuttx/usb/usbhost.h>
#include <nuttx/usb/usbhost_devaddr.h>

#include "hardware/bio.h"
#include "hardware/bio_usbports.h"
#include "bao1x_usbhost.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#ifndef CONFIG_BAO1X_USBHOST_PRIO
#  define CONFIG_BAO1X_USBHOST_PRIO     100
#endif

#ifndef CONFIG_BAO1X_USBHOST_STACKSIZE
#  define CONFIG_BAO1X_USBHOST_STACKSIZE 2048
#endif

#define BUFSIZE         256     /* DRVR_ALLOC buffers */
#define NASYNCH         8       /* asynchronous transfers waiting at once */
#define LINE_TICKS      MSEC2TICK(100)
#define INT_WAIT_MS     1000    /* an interrupt IN waits this long, then EAGAIN */
#define BULK_WAIT_MS    5000    /* a bulk endpoint may NAK this long */
#define TRIES           3
#define SILENT_LIMIT    100     /* about a second of polls with no answer */

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct bao_ep_s
{
  uint8_t port;
  uint8_t addr;                 /* device address */
  uint8_t epno;
  uint8_t in;
  uint8_t xfrtype;
  uint8_t interval;             /* ms */
  uint16_t mps;
  int toggle;

  /* An asynchronous transfer waiting on this endpoint */

  usbhost_asynch_t callback;
  FAR void *arg;
  FAR uint8_t *buffer;
  size_t buflen;
  clock_t due;
  uint16_t silent;              /* polls in a row with no answer at all */
};

struct bao_rhport_s
{
  struct usbhost_roothubport_s rh;
  struct usbhost_devaddr_s devgen;
  struct bao_ep_s ep0;
  bool connected;               /* what the last line state said */
  bool change;                  /* not yet given to wait() */
  bool lowspeed;
  bool resetting;               /* SE0 is ours: not a detach */
  uint8_t gone;                 /* line states in a row with nothing there */
  uint8_t fails;                /* enumerations failed since the attach */
  volatile bool refind;         /* stopped answering: take it off, find it again */
  volatile uint32_t gen;        /* counts detaches */
};

struct bao_usbhost_s
{
  struct usbhost_driver_s drvr;         /* must be first */
  struct usbhost_connection_s conn;
  struct bao_rhport_s port[BIO_USBP_MAX];
  int nports;
  rmutex_t lock;                        /* the BIO core, one transaction at a time */
  mutex_t alock;                        /* the asynchronous list */
  sem_t pscsem;
  bool pscwait;
  FAR struct bao_ep_s *asynch[NASYNCH];
};

/****************************************************************************
 * Private Function Prototypes
 ****************************************************************************/

static int bao_wait(FAR struct usbhost_connection_s *conn,
                    FAR struct usbhost_hubport_s **hport);
static int bao_enumerate(FAR struct usbhost_connection_s *conn,
                         FAR struct usbhost_hubport_s *hport);

static int bao_ep0configure(FAR struct usbhost_driver_s *drvr,
                            usbhost_ep_t ep0, uint8_t funcaddr,
                            uint8_t speed, uint16_t maxpacketsize);
static int bao_epalloc(FAR struct usbhost_driver_s *drvr,
                       FAR const struct usbhost_epdesc_s *epdesc,
                       FAR usbhost_ep_t *ep);
static int bao_epfree(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep);
static int bao_alloc(FAR struct usbhost_driver_s *drvr,
                     FAR uint8_t **buffer, FAR size_t *maxlen);
static int bao_free(FAR struct usbhost_driver_s *drvr,
                    FAR uint8_t *buffer);
static int bao_ioalloc(FAR struct usbhost_driver_s *drvr,
                       FAR uint8_t **buffer, size_t buflen);
static int bao_iofree(FAR struct usbhost_driver_s *drvr,
                      FAR uint8_t *buffer);
static int bao_ctrlin(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep0,
                      FAR const struct usb_ctrlreq_s *req,
                      FAR uint8_t *buffer);
static int bao_ctrlout(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep0,
                       FAR const struct usb_ctrlreq_s *req,
                       FAR const uint8_t *buffer);
static ssize_t bao_transfer(FAR struct usbhost_driver_s *drvr,
                            usbhost_ep_t ep, FAR uint8_t *buffer,
                            size_t buflen);
#ifdef CONFIG_USBHOST_ASYNCH
static int bao_asynch(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep,
                      FAR uint8_t *buffer, size_t buflen,
                      usbhost_asynch_t callback, FAR void *arg);
#endif
static int bao_cancel(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep);
#ifdef CONFIG_USBHOST_HUB
static int bao_connect(FAR struct usbhost_driver_s *drvr,
                       FAR struct usbhost_hubport_s *hport,
                       bool connected);
#endif
static void bao_disconnect(FAR struct usbhost_driver_s *drvr,
                           FAR struct usbhost_hubport_s *hport);

/****************************************************************************
 * Private Data
 ****************************************************************************/

static struct bao_usbhost_s g_usbhost;

/****************************************************************************
 * Private Functions
 ****************************************************************************/

void bio_usbp_delay_us(uint32_t us)
{
  if (us >= 2000)
    {
      nxsig_usleep(us);
    }
  else
    {
      up_udelay(us);
    }
}

static int bao_errno(int r)
{
  switch (r)
    {
      case BIO_USBP_OK:
        return OK;
      case BIO_USBP_NAK:
        return -EAGAIN;
      case BIO_USBP_E_TIMEOUT:
        return -ETIMEDOUT;
      case BIO_USBP_E_STALL:
        return -EPERM;
      case BIO_USBP_E_NODEVICE:
        return -ENODEV;
      case BIO_USBP_E_ARG:
        return -EINVAL;
      default:
        return -EIO;
    }
}

static FAR struct bao_rhport_s *
bao_portof(FAR struct bao_usbhost_s *priv,
           FAR struct usbhost_hubport_s *hport)
{
  int i;

  for (i = 0; i < priv->nports; i++)
    {
      if (&priv->port[i].rh.hport == hport)
        {
          return &priv->port[i];
        }
    }

  return NULL;
}

/* Hands a change of connection to wait() */

static void bao_notify(FAR struct bao_usbhost_s *priv)
{
  if (priv->pscwait)
    {
      priv->pscwait = false;
      nxsem_post(&priv->pscsem);
    }
}

/* Ends every asynchronous transfer on a port with result */

static void bao_asynch_fail(FAR struct bao_usbhost_s *priv, int port,
                            int result)
{
  usbhost_asynch_t cb[NASYNCH];
  FAR void *arg[NASYNCH];
  int n = 0;
  int i;

  nxmutex_lock(&priv->alock);
  for (i = 0; i < NASYNCH; i++)
    {
      FAR struct bao_ep_s *ep = priv->asynch[i];

      if (ep != NULL && (port < 0 || ep->port == port))
        {
          cb[n] = ep->callback;
          arg[n] = ep->arg;
          n++;
          ep->callback = NULL;
          priv->asynch[i] = NULL;
        }
    }

  nxmutex_unlock(&priv->alock);

  for (i = 0; i < n; i++)
    {
      if (cb[i] != NULL)
        {
          cb[i](arg[i], result);
        }
    }
}

static void bao_detach(FAR struct bao_usbhost_s *priv, int i)
{
  FAR struct bao_rhport_s *rp = &priv->port[i];
  FAR struct usbhost_class_s *devclass;

  uinfo("port %d: detached\n", i);
  nxrmutex_lock(&priv->lock);
  bio_usbp_keepalive(i, 0);
  rp->connected = false;
  rp->fails = 0;
  rp->refind = false;
  rp->gen++;
  rp->change = true;
  devclass = rp->rh.hport.devclass;
  rp->rh.hport.devclass = NULL;
  rp->rh.hport.funcaddr = 0;
  nxrmutex_unlock(&priv->lock);

  bao_asynch_fail(priv, i, -ENODEV);

  if (devclass != NULL)
    {
      CLASS_DISCONNECTED(devclass);
    }

  bao_notify(priv);
}

/* Polls the interrupt endpoints that have an asynchronous transfer
 * waiting, each at its own interval.
 */

static void bao_asynch_poll(FAR struct bao_usbhost_s *priv)
{
  clock_t now = clock_systime_ticks();
  int lost = -1;
  int i;

  for (i = 0; i < NASYNCH; i++)
    {
      FAR struct bao_ep_s *ep;
      usbhost_asynch_t cb = NULL;
      FAR void *arg = NULL;
      int nak = 0;
      int r;

      nxmutex_lock(&priv->alock);
      ep = priv->asynch[i];
      if (ep == NULL || (sclock_t)(now - ep->due) < 0)
        {
          nxmutex_unlock(&priv->alock);
          continue;
        }

      nxrmutex_lock(&priv->lock);
      if (ep->in)
        {
          r = bio_usbp_in(ep->port, ep->addr, ep->epno, &ep->toggle,
                          ep->buffer, (int)ep->buflen, &nak);
        }
      else
        {
          r = bio_usbp_out(ep->port, ep->addr, ep->epno, ep->toggle,
                           ep->buffer, (int)ep->buflen);
          if (r == BIO_USBP_NAK)
            {
              nak = 1;
              r = 0;
            }
          else if (r == BIO_USBP_OK)
            {
              ep->toggle ^= 1;
              r = (int)ep->buflen;
            }
        }

      nxrmutex_unlock(&priv->lock);

      if (nak || r == BIO_USBP_E_TIMEOUT || r == BIO_USBP_E_CRC ||
          r == BIO_USBP_E_PROTOCOL)
        {

          ep->silent = r == BIO_USBP_E_TIMEOUT ? ep->silent + 1 : 0;
          if (ep->silent >= SILENT_LIMIT)
            {
              ep->silent = 0;
              lost = ep->port;
            }

          ep->due = now + MSEC2TICK(ep->interval ? ep->interval : 10);
          nxmutex_unlock(&priv->alock);
          if (lost >= 0)
            {
              break;
            }

          continue;
        }

      ep->silent = 0;

      cb = ep->callback;
      arg = ep->arg;
      ep->callback = NULL;
      priv->asynch[i] = NULL;
      nxmutex_unlock(&priv->alock);

      if (cb != NULL)
        {
          cb(arg, r >= 0 ? (ssize_t)r : (ssize_t)bao_errno(r));
        }
    }

  if (lost >= 0)
    {
      priv->port[lost].refind = true;
    }
}

static int bao_monitor(int argc, FAR char *argv[])
{
  FAR struct bao_usbhost_s *priv = &g_usbhost;
  clock_t next_line = 0;
  int i;

  for (; ; )
    {
      clock_t now;

      nxsig_usleep(5000);
      bao_asynch_poll(priv);

      now = clock_systime_ticks();
      if ((sclock_t)(now - next_line) < 0)
        {
          continue;
        }

      next_line = now + LINE_TICKS;
      for (i = 0; i < priv->nports; i++)
        {
          FAR struct bao_rhport_s *rp = &priv->port[i];
          bool present;
          int ls;

          if (rp->resetting)
            {
              continue;
            }

          if (rp->refind && rp->connected)
            {
              syslog(LOG_WARNING, "usb port %d: device stopped answering, "
                     "finding it again\n", i + 1);
              bao_detach(priv, i);
              continue;
            }

          nxrmutex_lock(&priv->lock);
          ls = bio_usbp_line_state(i);
          nxrmutex_unlock(&priv->lock);
          if (ls < 0)
            {
              continue;
            }

          present = ls == BIO_USBP_LINE_LOW || ls == BIO_USBP_LINE_FULL;
          if (present)
            {
              rp->gone = 0;
              if (!rp->connected)
                {
                  uinfo("port %d: %s speed device\n", i,
                        ls == BIO_USBP_LINE_LOW ? "low" : "full");
                  rp->connected = true;
                  rp->lowspeed = ls == BIO_USBP_LINE_LOW;
                  rp->change = true;
                  bao_notify(priv);
                }
            }
          else if (rp->connected && ++rp->gone >= 2)
            {
              rp->gone = 0;
              bao_detach(priv, i);
            }
        }
    }

  return 0;
}

/****************************************************************************
 * Connection
 ****************************************************************************/

static int bao_wait(FAR struct usbhost_connection_s *conn,
                    FAR struct usbhost_hubport_s **hport)
{
  FAR struct bao_usbhost_s *priv = &g_usbhost;
  int i;

  for (; ; )
    {
      nxrmutex_lock(&priv->lock);
      for (i = 0; i < priv->nports; i++)
        {
          FAR struct bao_rhport_s *rp = &priv->port[i];

          if (rp->change)
            {
              rp->change = false;
              rp->rh.hport.connected = rp->connected;
              *hport = &rp->rh.hport;
              nxrmutex_unlock(&priv->lock);
              return OK;
            }
        }

      priv->pscwait = true;
      nxrmutex_unlock(&priv->lock);
      nxsem_wait_uninterruptible(&priv->pscsem);
    }
}

static int bao_enumerate(FAR struct usbhost_connection_s *conn,
                         FAR struct usbhost_hubport_s *hport)
{
  FAR struct bao_usbhost_s *priv = &g_usbhost;
  FAR struct bao_rhport_s *rp = bao_portof(priv, hport);
  uint32_t gen;
  int i;
  int ret;

  if (rp == NULL)
    {
      return -EINVAL;
    }

  gen = rp->gen;

  if (!rp->connected)
    {
      return -ENODEV;
    }

  i = hport->port;

  /* Let the device's supply settle, then reset it at its speed. */

  nxrmutex_lock(&priv->lock);
  bio_usbp_set_speed(i, !rp->lowspeed);
  nxrmutex_unlock(&priv->lock);
  nxsig_usleep(100000);

  rp->resetting = true;
  nxrmutex_lock(&priv->lock);
  ret = bio_usbp_reset_hold(i);
  nxrmutex_unlock(&priv->lock);
  nxsig_usleep(50000);
  nxrmutex_lock(&priv->lock);
  ret |= bio_usbp_reset_release(i);
  ret |= bio_usbp_keepalive(i, 1);
  nxrmutex_unlock(&priv->lock);
  rp->resetting = false;
  if (ret != 0)
    {
      return -EIO;
    }

  nxsig_usleep(20000);

  hport->speed = rp->lowspeed ? USB_SPEED_LOW : USB_SPEED_FULL;
  hport->funcaddr = 0;
  priv->port[i].ep0.addr = 0;
  priv->port[i].ep0.mps = 8;

  uinfo("port %d: enumerating\n", i);
  ret = usbhost_enumerate(hport, &hport->devclass);

  if (rp->gen != gen)
    {
      FAR struct usbhost_class_s *devclass = hport->devclass;

      hport->devclass = NULL;
      if (devclass != NULL)
        {
          CLASS_DISCONNECTED(devclass);
        }

      return -ENODEV;
    }

  if (ret < 0)
    {
      uerr("ERROR: port %d: enumeration failed: %d\n", i, ret);

      /* Try again from the attach, twice more: the next line state that
       * shows the device reports it as newly attached.
       */

      nxrmutex_lock(&priv->lock);
      bio_usbp_keepalive(i, 0);
      if (++rp->fails < 3)
        {
          rp->connected = false;
        }

      nxrmutex_unlock(&priv->lock);
    }
  else
    {
      rp->fails = 0;
    }

  return ret;
}

/****************************************************************************
 * Driver operations
 ****************************************************************************/

static int bao_ep0configure(FAR struct usbhost_driver_s *drvr,
                            usbhost_ep_t ep0, uint8_t funcaddr,
                            uint8_t speed, uint16_t maxpacketsize)
{
  FAR struct bao_ep_s *ep = (FAR struct bao_ep_s *)ep0;

  ep->addr = funcaddr;
  ep->mps = maxpacketsize;
  return OK;
}

static int bao_epalloc(FAR struct usbhost_driver_s *drvr,
                       FAR const struct usbhost_epdesc_s *epdesc,
                       FAR usbhost_ep_t *ep)
{
  FAR struct bao_usbhost_s *priv = (FAR struct bao_usbhost_s *)drvr;
  FAR struct bao_rhport_s *rp = bao_portof(priv, epdesc->hport);
  FAR struct bao_ep_s *e;

  if (rp == NULL)
    {
      return -EINVAL;
    }

  e = kmm_zalloc(sizeof(struct bao_ep_s));
  if (e == NULL)
    {
      return -ENOMEM;
    }

  e->port = epdesc->hport->port;
  e->addr = epdesc->hport->funcaddr;
  e->epno = epdesc->addr & USB_EPNO_MASK;
  e->in = epdesc->in;
  e->xfrtype = epdesc->xfrtype;
  e->interval = epdesc->interval;
  e->mps = epdesc->mxpacketsize;
  *ep = (usbhost_ep_t)e;
  return OK;
}

static int bao_epfree(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep)
{
  FAR struct bao_usbhost_s *priv = (FAR struct bao_usbhost_s *)drvr;
  int i;

  nxmutex_lock(&priv->alock);
  for (i = 0; i < NASYNCH; i++)
    {
      if (priv->asynch[i] == (FAR struct bao_ep_s *)ep)
        {
          priv->asynch[i] = NULL;
        }
    }

  nxmutex_unlock(&priv->alock);
  kmm_free(ep);
  return OK;
}

static int bao_alloc(FAR struct usbhost_driver_s *drvr,
                     FAR uint8_t **buffer, FAR size_t *maxlen)
{
  *buffer = kmm_malloc(BUFSIZE);
  if (*buffer == NULL)
    {
      return -ENOMEM;
    }

  *maxlen = BUFSIZE;
  return OK;
}

static int bao_free(FAR struct usbhost_driver_s *drvr, FAR uint8_t *buffer)
{
  kmm_free(buffer);
  return OK;
}

static int bao_ioalloc(FAR struct usbhost_driver_s *drvr,
                       FAR uint8_t **buffer, size_t buflen)
{
  *buffer = kmm_malloc(buflen);
  return *buffer != NULL ? OK : -ENOMEM;
}

static int bao_iofree(FAR struct usbhost_driver_s *drvr,
                      FAR uint8_t *buffer)
{
  kmm_free(buffer);
  return OK;
}

static int bao_control(FAR struct bao_usbhost_s *priv,
                       FAR struct bao_ep_s *ep,
                       FAR const struct usb_ctrlreq_s *req,
                       FAR uint8_t *buffer)
{
  int len = req->len[0] | (req->len[1] << 8);
  int r;

  if (!priv->port[ep->port].connected)
    {
      return -ENODEV;
    }

  nxrmutex_lock(&priv->lock);
  r = bio_usbp_control(ep->port, ep->addr, ep->mps,
                       (FAR const uint8_t *)req, buffer, len);
  nxrmutex_unlock(&priv->lock);
  if (r < 0)
    {
      uinfo("control %02x %02x on port %d: %d\n",
            req->type, req->req, ep->port, r);
      return bao_errno(r);
    }

  return OK;
}

static int bao_ctrlin(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep0,
                      FAR const struct usb_ctrlreq_s *req,
                      FAR uint8_t *buffer)
{
  return bao_control((FAR struct bao_usbhost_s *)drvr,
                     (FAR struct bao_ep_s *)ep0, req, buffer);
}

static int bao_ctrlout(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep0,
                       FAR const struct usb_ctrlreq_s *req,
                       FAR const uint8_t *buffer)
{
  return bao_control((FAR struct bao_usbhost_s *)drvr,
                     (FAR struct bao_ep_s *)ep0, req, (FAR uint8_t *)buffer);
}

/* Waits out one NAK. A bulk endpoint is asked again at once for a while,
 * then once a tick; an interrupt endpoint at its interval.
 */

static void bao_nakwait(FAR struct bao_ep_s *ep, int naks)
{
  if (ep->xfrtype == USB_EP_ATTR_XFER_INT)
    {
      nxsig_usleep((ep->interval ? ep->interval : 10) * 1000);
    }
  else if (naks < 50)
    {
      up_udelay(100);
    }
  else
    {
      nxsig_usleep(1000);
    }
}

static ssize_t bao_failed(FAR struct bao_usbhost_s *priv,
                          FAR struct bao_ep_s *e, int r)
{
  FAR struct bao_rhport_s *rp = &priv->port[e->port];
  int ls;

  nxrmutex_lock(&priv->lock);
  ls = bio_usbp_line_state(e->port);
  nxrmutex_unlock(&priv->lock);

  nxsig_usleep(e->xfrtype == USB_EP_ATTR_XFER_INT && e->interval ?
               e->interval * 1000 : 10000);

  if (ls == BIO_USBP_LINE_NONE)
    {
      if (rp->gone == 0)
        {
          rp->gone = 1;
        }

      return -ENODEV;
    }

  if (r == BIO_USBP_E_TIMEOUT && ++e->silent >= 100)
    {
      e->silent = 0;
      rp->refind = true;
    }

  if (e->xfrtype == USB_EP_ATTR_XFER_INT)
    {
      return -EAGAIN;
    }

  return bao_errno(r);
}

static ssize_t bao_transfer(FAR struct usbhost_driver_s *drvr,
                            usbhost_ep_t ep, FAR uint8_t *buffer,
                            size_t buflen)
{
  FAR struct bao_usbhost_s *priv = (FAR struct bao_usbhost_s *)drvr;
  FAR struct bao_ep_s *e = (FAR struct bao_ep_s *)ep;
  clock_t start = clock_systime_ticks();
  clock_t limit = MSEC2TICK(e->xfrtype == USB_EP_ATTR_XFER_INT ?
                            INT_WAIT_MS : BULK_WAIT_MS);
  size_t moved = 0;
  int naks = 0;
  int errs = 0;

  for (; ; )
    {
      int chunk = (int)(buflen - moved);
      int nak = 0;
      int r;

      if (!priv->port[e->port].connected)
        {
          return -ENODEV;
        }

      if (chunk > e->mps)
        {
          chunk = e->mps;
        }

      nxrmutex_lock(&priv->lock);
      if (e->in)
        {
          r = bio_usbp_in(e->port, e->addr, e->epno, &e->toggle,
                          buffer + moved, chunk, &nak);
        }
      else
        {
          r = bio_usbp_out(e->port, e->addr, e->epno, e->toggle,
                           buffer + moved, chunk);
          if (r == BIO_USBP_NAK)
            {
              nak = 1;
            }
          else if (r == BIO_USBP_OK)
            {
              e->toggle ^= 1;
              r = chunk;
            }
        }

      nxrmutex_unlock(&priv->lock);

      if (r == BIO_USBP_E_TIMEOUT || r == BIO_USBP_E_CRC ||
          r == BIO_USBP_E_PROTOCOL)
        {
          if (++errs < TRIES)
            {
              continue;
            }

          return bao_failed(priv, e, r);
        }

      if (r < 0 && !nak)
        {
          return bao_errno(r);
        }

      if (nak)
        {
          if (clock_systime_ticks() - start > limit)
            {
              return moved > 0 ? (ssize_t)moved :
                     (e->xfrtype == USB_EP_ATTR_XFER_INT ? -EAGAIN :
                      -ETIMEDOUT);
            }

          bao_nakwait(e, naks++);
          continue;
        }

      errs = 0;
      naks = 0;
      e->silent = 0;
      moved += r;

      /* A short packet ends a transfer; on an interrupt endpoint one
       * packet is one report, and the transfer ends with it.
       */

      if (moved >= buflen ||
          (e->in && (r < e->mps || e->xfrtype == USB_EP_ATTR_XFER_INT)))
        {
          return (ssize_t)moved;
        }
    }
}

#ifdef CONFIG_USBHOST_ASYNCH
static int bao_asynch(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep,
                      FAR uint8_t *buffer, size_t buflen,
                      usbhost_asynch_t callback, FAR void *arg)
{
  FAR struct bao_usbhost_s *priv = (FAR struct bao_usbhost_s *)drvr;
  FAR struct bao_ep_s *e = (FAR struct bao_ep_s *)ep;
  int free_slot = -1;
  int i;

  if (!priv->port[e->port].connected)
    {
      return -ENODEV;
    }

  nxmutex_lock(&priv->alock);
  for (i = 0; i < NASYNCH; i++)
    {
      if (priv->asynch[i] == e)
        {
          nxmutex_unlock(&priv->alock);
          return -EBUSY;
        }

      if (priv->asynch[i] == NULL && free_slot < 0)
        {
          free_slot = i;
        }
    }

  if (free_slot < 0)
    {
      nxmutex_unlock(&priv->alock);
      return -ENOMEM;
    }

  e->callback = callback;
  e->arg = arg;
  e->buffer = buffer;
  e->buflen = buflen > e->mps ? e->mps : buflen;
  e->due = clock_systime_ticks();
  priv->asynch[free_slot] = e;
  nxmutex_unlock(&priv->alock);
  return OK;
}
#endif

static int bao_cancel(FAR struct usbhost_driver_s *drvr, usbhost_ep_t ep)
{
  FAR struct bao_usbhost_s *priv = (FAR struct bao_usbhost_s *)drvr;
  FAR struct bao_ep_s *e = (FAR struct bao_ep_s *)ep;
  usbhost_asynch_t cb = NULL;
  FAR void *arg = NULL;
  int i;

  nxmutex_lock(&priv->alock);
  for (i = 0; i < NASYNCH; i++)
    {
      if (priv->asynch[i] == e)
        {
          cb = e->callback;
          arg = e->arg;
          e->callback = NULL;
          priv->asynch[i] = NULL;
        }
    }

  nxmutex_unlock(&priv->alock);
  if (cb != NULL)
    {
      cb(arg, -ESHUTDOWN);
    }

  return OK;
}

#ifdef CONFIG_USBHOST_HUB
static int bao_connect(FAR struct usbhost_driver_s *drvr,
                       FAR struct usbhost_hubport_s *hport,
                       bool connected)
{
  return -ENOSYS;
}
#endif

static void bao_disconnect(FAR struct usbhost_driver_s *drvr,
                           FAR struct usbhost_hubport_s *hport)
{
  hport->devclass = NULL;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

int bao1x_usbhost_load(FAR const uint8_t *dp, FAR const uint8_t *dm,
                       int nports)
{
  if (nports < 1 || nports > BIO_USBP_MAX)
    {
      return -EINVAL;
    }

  g_usbhost.nports = nports;
  return bio_usbp_load(dp, dm, nports) == 0 ? OK : -EIO;
}

FAR struct usbhost_connection_s *bao1x_usbhost_initialize(void)
{
  FAR struct bao_usbhost_s *priv = &g_usbhost;
  FAR struct usbhost_driver_s *drvr = &priv->drvr;
  int i;

  if (priv->nports == 0)
    {
      return NULL;
    }

  nxrmutex_init(&priv->lock);
  nxmutex_init(&priv->alock);
  nxsem_init(&priv->pscsem, 0, 0);

  drvr->ep0configure = bao_ep0configure;
  drvr->epalloc      = bao_epalloc;
  drvr->epfree       = bao_epfree;
  drvr->alloc        = bao_alloc;
  drvr->free         = bao_free;
  drvr->ioalloc      = bao_ioalloc;
  drvr->iofree       = bao_iofree;
  drvr->ctrlin       = bao_ctrlin;
  drvr->ctrlout      = bao_ctrlout;
  drvr->transfer     = bao_transfer;
#ifdef CONFIG_USBHOST_ASYNCH
  drvr->asynch       = bao_asynch;
#endif
  drvr->cancel       = bao_cancel;
#ifdef CONFIG_USBHOST_HUB
  drvr->connect      = bao_connect;
#endif
  drvr->disconnect   = bao_disconnect;

  priv->conn.wait      = bao_wait;
  priv->conn.enumerate = bao_enumerate;

  for (i = 0; i < priv->nports; i++)
    {
      FAR struct bao_rhport_s *rp = &priv->port[i];
      FAR struct usbhost_hubport_s *hport = &rp->rh.hport;

      rp->ep0.port = (uint8_t)i;
      rp->ep0.mps = 8;
      rp->ep0.xfrtype = USB_EP_ATTR_XFER_CONTROL;
      hport->drvr = drvr;
      hport->ep0 = (usbhost_ep_t)&rp->ep0;
      hport->port = (uint8_t)i;
      hport->speed = USB_SPEED_FULL;
      usbhost_devaddr_initialize(&rp->devgen);
      rp->rh.pdevgen = &rp->devgen;
    }

  bio_usbp_started();

  if (kthread_create("usbports", CONFIG_BAO1X_USBHOST_PRIO,
                     CONFIG_BAO1X_USBHOST_STACKSIZE, bao_monitor, NULL) < 0)
    {
      return NULL;
    }

  return &priv->conn;
}
