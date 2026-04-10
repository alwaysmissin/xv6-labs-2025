#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "net.h"

// xv6's ethernet and IP addresses
static uint8 local_mac[ETHADDR_LEN] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
static uint32 local_ip = MAKE_IP_ADDR(10, 0, 2, 15);

// qemu host's ethernet address.
static uint8 host_mac[ETHADDR_LEN] = { 0x52, 0x55, 0x0a, 0x00, 0x02, 0x02 };

#define MAX_BUF_SIZE 2048
#define MAX_QUEUE_SIZE 16
#define MAX_PORT_NUM 8

struct queue_item {
  char buf[MAX_BUF_SIZE];
  int len;
};

struct port_info {
  uint8 enable;
  uint16 port;
  uint8 head;
  uint8 tail;
  int chan;
  struct queue_item queue[MAX_QUEUE_SIZE];
};

static inline int queue_full(struct port_info *pport_info)
{
  return (pport_info->tail + 1) % MAX_QUEUE_SIZE == pport_info->head;
}

static inline int queue_empty(struct port_info *pport_info)
{
  return (pport_info->head == pport_info->tail);
}

static inline int queue_push(struct port_info *pport_info, const char *buf, int len)
{
  if (!pport_info->enable || queue_full(pport_info))
  {
    return -1;
  }
  struct queue_item *item = &pport_info->queue[pport_info->tail];
  if (len > MAX_BUF_SIZE)
    len = MAX_BUF_SIZE;

  memmove(item->buf, buf, len);
  item->len = len;

  pport_info->tail = (pport_info->tail + 1) % MAX_QUEUE_SIZE;

  return 0;
}

static inline int queue_pop(struct port_info *pport_info, char *buf, int *len)
{
  if (!pport_info->enable || queue_empty(pport_info))
  {
    return -1;
  }
  struct queue_item *item = &pport_info->queue[pport_info->head];
  *len = item->len;
  memmove(buf, item->buf, *len);

  pport_info->head = (pport_info->head + 1) % MAX_QUEUE_SIZE;
  return 0;
}
static struct spinlock netlock;
struct port_info port_info_l[MAX_PORT_NUM];

void
netinit(void)
{
  initlock(&netlock, "netlock");
  memset(port_info_l, 0, sizeof(port_info_l));
}


//
// bind(int port)
// prepare to receive UDP packets address to the port,
// i.e. allocate any queues &c needed.
//
uint64
sys_bind(void)
{
  //
  // Your code here.
  //

  int port = 0;
  argint(0, &port);
  
  acquire(&netlock);
  for (int i = 0;i < MAX_PORT_NUM;i ++)
  {
    if (!port_info_l[i].enable)
    {
      struct port_info *pport_info = &port_info_l[i];
      pport_info->enable = 1;
      pport_info->port = port;
      pport_info->head = pport_info->tail = 0;
      release(&netlock);
      return 0;
    }
  }
  release(&netlock);

  return -1;
}

//
// unbind(int port)
// release any resources previously created by bind(port);
// from now on UDP packets addressed to port should be dropped.
//
uint64
sys_unbind(void)
{
  //
  // Optional: Your code here.
  //

  return 0;
}

//
// recv(int dport, int *src, short *sport, char *buf, int maxlen)
// if there's a received UDP packet already queued that was
// addressed to dport, then return it.
// otherwise wait for such a packet.
//
// sets *src to the IP source address.
// sets *sport to the UDP source port.
// copies up to maxlen bytes of UDP payload to buf.
// returns the number of bytes copied,
// and -1 if there was an error.
//
// dport, *src, and *sport are host byte order.
// bind(dport) must previously have been called.
//
uint64
sys_recv(void)
{
  //
  // Your code here.
  //
  int dport = 0;
  uint64 src_addr = 0;
  uint64 sport_addr = 0;
  uint64 buf_addr = 0;
  int maxlen = 0;
  argint(0, &dport);
  argaddr(1, &src_addr);
  argaddr(2, &sport_addr);
  argaddr(3, &buf_addr);
  argint(4, &maxlen);

  acquire(&netlock);
  int binded_index = -1;
  // search for the port binded
  for (int i = 0;i < MAX_PORT_NUM; i ++)
  {
    if (port_info_l[i].enable && port_info_l[i].port == dport)
    {
      binded_index = i;
      break;
    }
  }
  if (binded_index == -1)
  {
    release(&netlock);
    return -1;
  }

  char buf[MAX_BUF_SIZE];
  int len = 0;
  while (queue_empty(&port_info_l[binded_index]))
  {
    sleep(&port_info_l[binded_index].chan, &netlock);
  }
  struct ip *pip = 0;
  struct udp *pudp = 0;
  if (!queue_pop(&port_info_l[binded_index], buf, &len))
  {
    pip = (struct ip*)buf;
    pudp = (struct udp*)(pip + 1);
    int src = ntohl(pip->ip_src);
    short sport = ntohs(pudp->sport);
    copyout(myproc()->pagetable, src_addr, (char*)&src, 4);
    copyout(myproc()->pagetable, sport_addr, (char*)&sport, 2);
    len = len - sizeof(struct ip) - sizeof(struct udp);
    if (len > maxlen)
      len = maxlen;
    release(&netlock);
    if (copyout(myproc()->pagetable, buf_addr, (char*)(pudp + 1), len))
    {
      return -1;
    }
    return len;
  }
  else {
    release(&netlock);
    return -1;
  }

}

// This code is lifted from FreeBSD's ping.c, and is copyrighsrct by the Regents
// of the University of California.
static unsigned short
in_cksum(const unsigned char *addr, int len)
{
  int nleft = len;
  const unsigned short *w = (const unsigned short *)addr;
  unsigned int sum = 0;
  unsigned short answer = 0;

  /*
   * Our algorithm is simple, using a 32 bit accumulator (sum), we add
   * sequential 16 bit words to it, and at the end, fold back all the
   * carry bits from the top 16 bits into the lower 16 bits.
   */
  while (nleft > 1)  {
    sum += *w++;
    nleft -= 2;
  }

  /* mop up an odd byte, if necessary */
  if (nleft == 1) {
    *(unsigned char *)(&answer) = *(const unsigned char *)w;
    sum += answer;
  }

  /* add back carry outs from top 16 bits to low 16 bits */
  sum = (sum & 0xffff) + (sum >> 16);
  sum += (sum >> 16);
  /* guaranteed now that the lower 16 bits of sum are correct */

  answer = ~sum; /* truncate to 16 bits */
  return answer;
}

//
// send(int sport, int dst, int dport, char *buf, int len)
//
uint64
sys_send(void)
{
  struct proc *p = myproc();
  int sport;
  int dst;
  int dport;
  uint64 bufaddr;
  int len;

  argint(0, &sport);
  argint(1, &dst);
  argint(2, &dport);
  argaddr(3, &bufaddr);
  argint(4, &len);

  int total = len + sizeof(struct eth) + sizeof(struct ip) + sizeof(struct udp);
  if(total > PGSIZE)
    return -1;

  char *buf = kalloc();
  if(buf == 0){
    printf("sys_send: kalloc failed\n");
    return -1;
  }
  memset(buf, 0, PGSIZE);

  struct eth *eth = (struct eth *) buf;
  memmove(eth->dhost, host_mac, ETHADDR_LEN);
  memmove(eth->shost, local_mac, ETHADDR_LEN);
  eth->type = htons(ETHTYPE_IP);

  struct ip *ip = (struct ip *)(eth + 1);
  ip->ip_vhl = 0x45; // version 4, header length 4*5
  ip->ip_tos = 0;
  ip->ip_len = htons(sizeof(struct ip) + sizeof(struct udp) + len);
  ip->ip_id = 0;
  ip->ip_off = 0;
  ip->ip_ttl = 100;
  ip->ip_p = IPPROTO_UDP;
  ip->ip_src = htonl(local_ip);
  ip->ip_dst = htonl(dst);
  ip->ip_sum = in_cksum((unsigned char *)ip, sizeof(*ip));

  struct udp *udp = (struct udp *)(ip + 1);
  udp->sport = htons(sport);
  udp->dport = htons(dport);
  udp->ulen = htons(len + sizeof(struct udp));

  char *payload = (char *)(udp + 1);
  if(copyin(p->pagetable, payload, bufaddr, len) < 0){
    kfree(buf);
    printf("send: copyin failed\n");
    return -1;
  }

  e1000_transmit(buf, total);

  return 0;
}

void
ip_rx(char *buf, int len)
{
  // don't delete this printf; make grade depends on it.
  static int seen_ip = 0;
  if(seen_ip == 0)
    printf("ip_rx: received an IP packet\n");
  seen_ip = 1;

  //
  // Your code here.
  //

  struct eth *peth = (struct eth *) buf;
  struct ip  *pip    = (struct ip  *) (peth + 1);

  // judge is it udp packet
  // if not udp packet, just return
  if (pip->ip_p != IPPROTO_UDP)
  {
    kfree(buf);
    return;
  }
  
  // judge its destination port has been binded
  struct udp *pudp = (struct udp *)(pip + 1);
  uint16 port = ntohs(pudp->dport);
  uint16 ip_len = ntohs(pip->ip_len);
  int binded_index = -1;
  acquire(&netlock);
  for (int i = 0;i < MAX_PORT_NUM;i ++)
  {
    if (port_info_l[i].enable && port_info_l[i].port == port)
    {
      binded_index = i;
      break;
    }
  }
  if (binded_index < 0)
  {
    release(&netlock);
    kfree(buf);
    return;
  }

  // save the packet where the `recv` can find
  // but, for any given port, no more than 16 packets should be saved
  // if 16 are already waiting for recv(), an incoming packet for that port should be dropped
  queue_push(&port_info_l[binded_index], (char*)pip, ip_len);
  kfree(buf);
  wakeup(&port_info_l[binded_index].chan);
  release(&netlock);
  
}

//
// send an ARP reply packet to tell qemu to map
// xv6's ip address to its ethernet address.
// this is the bare minimum needed to persuade
// qemu to send IP packets to xv6; the real ARP
// protocol is more complex.
//
void
arp_rx(char *inbuf)
{
  static int seen_arp = 0;

  if(seen_arp){
    kfree(inbuf);
    return;
  }
  printf("arp_rx: received an ARP packet\n");
  seen_arp = 1;

  struct eth *ineth = (struct eth *) inbuf;
  struct arp *inarp = (struct arp *) (ineth + 1);

  char *buf = kalloc();
  if(buf == 0)
    panic("send_arp_reply");
  
  struct eth *eth = (struct eth *) buf;
  memmove(eth->dhost, ineth->shost, ETHADDR_LEN); // ethernet destination = query source
  memmove(eth->shost, local_mac, ETHADDR_LEN); // ethernet source = xv6's ethernet address
  eth->type = htons(ETHTYPE_ARP);

  struct arp *arp = (struct arp *)(eth + 1);
  arp->hrd = htons(ARP_HRD_ETHER);
  arp->pro = htons(ETHTYPE_IP);
  arp->hln = ETHADDR_LEN;
  arp->pln = sizeof(uint32);
  arp->op = htons(ARP_OP_REPLY);

  memmove(arp->sha, local_mac, ETHADDR_LEN);
  arp->sip = htonl(local_ip);
  memmove(arp->tha, ineth->shost, ETHADDR_LEN);
  arp->tip = inarp->sip;

  e1000_transmit(buf, sizeof(*eth) + sizeof(*arp));

  kfree(inbuf);
}

void
net_rx(char *buf, int len)
{
  struct eth *eth = (struct eth *) buf;

  if(len >= sizeof(struct eth) + sizeof(struct arp) &&
     ntohs(eth->type) == ETHTYPE_ARP){
    arp_rx(buf);
  } else if(len >= sizeof(struct eth) + sizeof(struct ip) &&
     ntohs(eth->type) == ETHTYPE_IP){
    ip_rx(buf, len);
  } else {
    kfree(buf);
  }
}
