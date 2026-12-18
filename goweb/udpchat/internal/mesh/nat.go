package mesh

import (
	"bufio"
	"context"
	"encoding/binary"
	"encoding/hex"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"os"
	"strconv"
	"strings"
	"time"
)

// mapPort asks the home router to forward UDP port to us: UPnP IGD first, then NAT-PMP.
// It returns the public "ip:port".
func mapPort(ctx context.Context, port int) (string, error) {
	if a, err := upnpMap(ctx, port); err == nil {
		return a, nil
	}
	return natpmpMap(port)
}

// --- NAT-PMP (RFC 6886) ---

func gateway() (net.IP, error) {
	f, err := os.Open("/proc/net/route")
	if err != nil {
		return nil, err
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		fs := strings.Fields(sc.Text())
		if len(fs) > 2 && fs[1] == "00000000" {
			b, err := hex.DecodeString(fs[2])
			if err == nil && len(b) == 4 {
				return net.IPv4(b[3], b[2], b[1], b[0]), nil
			}
		}
	}
	return nil, errors.New("no default gateway")
}

func natpmpMap(port int) (string, error) {
	gw, err := gateway()
	if err != nil {
		return "", err
	}
	c, err := net.DialUDP("udp4", nil, &net.UDPAddr{IP: gw, Port: 5351})
	if err != nil {
		return "", err
	}
	defer c.Close()
	ask := func(req []byte, want int) ([]byte, error) {
		for wait := 250 * time.Millisecond; wait <= 2*time.Second; wait *= 2 {
			c.Write(req)
			c.SetReadDeadline(time.Now().Add(wait))
			buf := make([]byte, 16)
			n, err := c.Read(buf)
			if err == nil && n >= want && buf[0] == 0 && binary.BigEndian.Uint16(buf[2:4]) == 0 {
				return buf[:n], nil
			}
		}
		return nil, errors.New("no NAT-PMP answer")
	}
	pub, err := ask([]byte{0, 0}, 12)
	if err != nil {
		return "", err
	}
	ip := net.IP(pub[8:12])
	req := make([]byte, 12)
	req[1] = 1 // map UDP
	binary.BigEndian.PutUint16(req[4:], uint16(port))
	binary.BigEndian.PutUint16(req[6:], uint16(port))
	binary.BigEndian.PutUint32(req[8:], 7200)
	res, err := ask(req, 16)
	if err != nil {
		return "", err
	}
	return net.JoinHostPort(ip.String(), strconv.Itoa(int(binary.BigEndian.Uint16(res[10:12])))), nil
}

// --- UPnP IGD ---

func upnpMap(ctx context.Context, port int) (string, error) {
	loc, err := ssdp()
	if err != nil {
		return "", err
	}
	ctrl, svc, err := igdControl(ctx, loc)
	if err != nil {
		return "", err
	}
	local, err := localIPFor(loc)
	if err != nil {
		return "", err
	}
	args := fmt.Sprintf("<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>UDP</NewProtocol>"+
		"<NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"+
		"<NewPortMappingDescription>Driftline</NewPortMappingDescription><NewLeaseDuration>7200</NewLeaseDuration>", port, port, local)
	if _, err := soap(ctx, ctrl, svc, "AddPortMapping", args); err != nil {
		return "", err
	}
	body, err := soap(ctx, ctrl, svc, "GetExternalIPAddress", "")
	if err != nil {
		return "", err
	}
	i, j := strings.Index(body, "<NewExternalIPAddress>"), strings.Index(body, "</NewExternalIPAddress>")
	if i < 0 || j < i {
		return "", errors.New("no external address")
	}
	ip := net.ParseIP(strings.TrimSpace(body[i+len("<NewExternalIPAddress>") : j]))
	if ip == nil || ip.IsPrivate() || ip.IsUnspecified() {
		return "", errors.New("router has no public address (carrier NAT)")
	}
	return net.JoinHostPort(ip.String(), strconv.Itoa(port)), nil
}

func ssdp() (string, error) {
	c, err := net.ListenUDP("udp4", nil)
	if err != nil {
		return "", err
	}
	defer c.Close()
	req := "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n" +
		"ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n"
	c.WriteTo([]byte(req), &net.UDPAddr{IP: net.IPv4(239, 255, 255, 250), Port: 1900})
	c.SetReadDeadline(time.Now().Add(2500 * time.Millisecond))
	buf := make([]byte, 2048)
	for {
		n, _, err := c.ReadFrom(buf)
		if err != nil {
			return "", errors.New("no UPnP router")
		}
		for _, line := range strings.Split(string(buf[:n]), "\r\n") {
			if k, v, ok := strings.Cut(line, ":"); ok && strings.EqualFold(strings.TrimSpace(k), "location") {
				return strings.TrimSpace(v), nil
			}
		}
	}
}

func igdControl(ctx context.Context, loc string) (string, string, error) {
	req, _ := http.NewRequestWithContext(ctx, "GET", loc, nil)
	cl := &http.Client{Timeout: 3 * time.Second}
	resp, err := cl.Do(req)
	if err != nil {
		return "", "", err
	}
	defer resp.Body.Close()
	var dev struct {
		Services []struct {
			Type string `xml:"serviceType"`
			Ctrl string `xml:"controlURL"`
		} `xml:"device>deviceList>device>deviceList>device>serviceList>service"`
	}
	if err := xml.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&dev); err != nil {
		return "", "", err
	}
	base, _ := url.Parse(loc)
	for _, s := range dev.Services {
		if strings.Contains(s.Type, "WANIPConnection") || strings.Contains(s.Type, "WANPPPConnection") {
			u, err := base.Parse(s.Ctrl)
			if err != nil {
				continue
			}
			return u.String(), s.Type, nil
		}
	}
	return "", "", errors.New("router has no WAN IP service")
}

func soap(ctx context.Context, ctrl, svc, action, args string) (string, error) {
	body := `<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" ` +
		`s:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body><u:` + action + ` xmlns:u="` + svc + `">` +
		args + `</u:` + action + `></s:Body></s:Envelope>`
	req, _ := http.NewRequestWithContext(ctx, "POST", ctrl, strings.NewReader(body))
	req.Header.Set("Content-Type", `text/xml; charset="utf-8"`)
	req.Header.Set("SOAPAction", `"`+svc+`#`+action+`"`)
	resp, err := (&http.Client{Timeout: 3 * time.Second}).Do(req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 64<<10))
	if resp.StatusCode != 200 {
		return "", fmt.Errorf("router refused %s", action)
	}
	return string(b), nil
}

func localIPFor(loc string) (string, error) {
	u, err := url.Parse(loc)
	if err != nil {
		return "", err
	}
	c, err := net.Dial("udp4", u.Host)
	if err != nil {
		return "", err
	}
	defer c.Close()
	return c.LocalAddr().(*net.UDPAddr).IP.String(), nil
}
