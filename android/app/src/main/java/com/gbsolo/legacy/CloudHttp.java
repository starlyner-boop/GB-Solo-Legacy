package com.gbsolo.legacy;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/* Requêtes HTTPS pour la sauvegarde en ligne, appelées depuis le code natif
 * (src/launcher/http.cpp). Un seul fil natif l'utilise à la fois. */
public final class CloudHttp {
    public static int lastStatus;
    public static String lastError;

    public static byte[] request(String method, String url, String[] headers, byte[] body) {
        lastStatus = 0;
        lastError = null;
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(10000);
            c.setReadTimeout(30000);
            if (method.equals("PATCH")) {
                // HttpURLConnection ne connaît pas PATCH : Google accepte la surcharge
                c.setRequestMethod("POST");
                c.setRequestProperty("X-HTTP-Method-Override", "PATCH");
            } else {
                c.setRequestMethod(method);
            }
            for (String h : headers) {
                int i = h.indexOf(':');
                if (i > 0) c.setRequestProperty(h.substring(0, i).trim(), h.substring(i + 1).trim());
            }
            if (body != null && body.length > 0) {
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(body.length);
                OutputStream o = c.getOutputStream();
                o.write(body);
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
}
