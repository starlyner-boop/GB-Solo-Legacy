package com.gbsolo.legacy;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/* Requêtes HTTP(S) pour la sauvegarde en ligne (WebDAV), appelées depuis le
 * code natif (src/launcher/http.cpp). Un seul fil natif l'utilise à la fois. */
public final class CloudHttp {
    public static int lastStatus;
    public static String lastError;

    public static byte[] request(String method, String url, String[] headers, byte[] body) {
        lastStatus = 0;
        lastError = null;
        // HttpURLConnection refuse les méthodes WebDAV (MKCOL...) : requête écrite à la main
        switch (method) {
            case "GET": case "POST": case "PUT": case "DELETE": case "HEAD": break;
            default: return raw(method, url, headers, body);
        }
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(10000);
            c.setReadTimeout(30000);
            c.setRequestMethod(method);
            for (String h : headers) {
                int i = h.indexOf(':');
                if (i > 0) c.setRequestProperty(h.substring(0, i).trim(), h.substring(i + 1).trim());
            }
            if (method.equals("PUT") || (body != null && body.length > 0)) {
                int len = body == null ? 0 : body.length;
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(len);
                OutputStream o = c.getOutputStream();
                if (len > 0) o.write(body);
                o.close();
            }
            lastStatus = c.getResponseCode();
            InputStream in = lastStatus >= 400 ? c.getErrorStream() : c.getInputStream();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            if (in != null) {
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                in.close();
            }
            return out.toByteArray();
        } catch (Exception e) {
            lastError = e.toString();
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    /* HTTP/1.1 minimal sur socket (TLS avec vérification du nom d'hôte). */
    private static byte[] raw(String method, String url, String[] headers, byte[] body) {
        Socket sock = null;
        final String crlf = "\r\n";
        try {
            URL u = new URL(url);
            boolean tls = u.getProtocol().equals("https");
            int port = u.getPort() > 0 ? u.getPort() : (tls ? 443 : 80);
            if (tls) {
                SSLSocketFactory f = (SSLSocketFactory) SSLSocketFactory.getDefault();
                Socket plain = new Socket();
                plain.connect(new InetSocketAddress(u.getHost(), port), 10000);
                SSLSocket s = (SSLSocket) f.createSocket(plain, u.getHost(), port, true);
                SSLParameters p = s.getSSLParameters();
                p.setEndpointIdentificationAlgorithm("HTTPS");
                s.setSSLParameters(p);
                s.startHandshake();
                sock = s;
            } else {
                sock = new Socket();
                sock.connect(new InetSocketAddress(u.getHost(), port), 10000);
            }
            sock.setSoTimeout(30000);
            String path = u.getRawPath().isEmpty() ? "/" : u.getRawPath();
            if (u.getRawQuery() != null) path += "?" + u.getRawQuery();
            StringBuilder req = new StringBuilder();
            req.append(method).append(' ').append(path).append(" HTTP/1.1").append(crlf);
            req.append("Host: ").append(u.getHost()).append(u.getPort() > 0 ? ":" + u.getPort() : "").append(crlf);
            req.append("Connection: close").append(crlf);
            req.append("Content-Length: ").append(body == null ? 0 : body.length).append(crlf);
            for (String h : headers) req.append(h).append(crlf);
            req.append(crlf);
            OutputStream o = sock.getOutputStream();
            o.write(req.toString().getBytes(StandardCharsets.UTF_8));
            if (body != null && body.length > 0) o.write(body);
            o.flush();
            InputStream in = sock.getInputStream();
            ByteArrayOutputStream all = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) > 0) all.write(buf, 0, n);
            byte[] resp = all.toByteArray();
            String head = new String(resp, StandardCharsets.ISO_8859_1);
            int end = head.indexOf(crlf + crlf);
            String status = head.substring(0, head.indexOf(crlf));
            lastStatus = Integer.parseInt(status.split(" ")[1]);
            byte[] out = new byte[end < 0 ? 0 : resp.length - end - 4];
            if (end >= 0) System.arraycopy(resp, end + 4, out, 0, out.length);
            return out; // corps non décodé (inutile pour MKCOL)
        } catch (Exception e) {
            lastError = e.toString();
            return null;
        } finally {
            try {
                if (sock != null) sock.close();
            } catch (Exception ignored) {
            }
        }
    }
}
