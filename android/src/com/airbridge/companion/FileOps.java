package com.airbridge.companion;

import android.os.Environment;
import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.Locale;

public final class FileOps {

    private FileOps() {}

    public static File getRootDir() {
        try {
            return Environment.getExternalStorageDirectory().getCanonicalFile();
        } catch (IOException e) {
            return Environment.getExternalStorageDirectory();
        }
    }

    public static File resolveSafePath(String rawPath) {
        File root = getRootDir();
        if (rawPath == null || rawPath.trim().isEmpty() || "~".equals(rawPath.trim())) {
            return root;
        }
        String cleaned = rawPath.trim();
        File candidate;
        if (cleaned.startsWith("/")) {
            candidate = new File(cleaned);
        } else {
            candidate = new File(root, cleaned);
        }
        try {
            File canon = candidate.getCanonicalFile();
            String rootStr = root.getCanonicalPath();
            String candStr = canon.getCanonicalPath();
            if (candStr.equals(rootStr) || candStr.startsWith(rootStr + File.separator)) {
                return canon;
            }
        } catch (IOException ignored) {}
        return null;
    }

    public static String toRelativeDisplay(File f) {
        try {
            String rootStr = getRootDir().getCanonicalPath();
            String fStr = f.getCanonicalPath();
            if (fStr.equals(rootStr)) return "Internal Storage";
            if (fStr.startsWith(rootStr + File.separator)) {
                return "Internal Storage/" + fStr.substring(rootStr.length() + 1).replace(File.separatorChar, '/');
            }
            return fStr;
        } catch (IOException e) {
            return f.getAbsolutePath();
        }
    }

    public static String sanitizeFilename(String name) {
        if (name == null) return "file.bin";
        String base = new File(name).getName().replaceAll("[\\x00-\\x1f\\\\/:*?\"<>|]", "_").trim();
        if (base.isEmpty() || ".".equals(base) || "..".equals(base)) {
            return "file_" + System.currentTimeMillis();
        }
        return base;
    }

    public static String guessMime(String name) {
        String lower = name != null ? name.toLowerCase(Locale.US) : "";
        if (lower.endsWith(".jpg") || lower.endsWith(".jpeg")) return "image/jpeg";
        if (lower.endsWith(".png")) return "image/png";
        if (lower.endsWith(".webp")) return "image/webp";
        if (lower.endsWith(".gif")) return "image/gif";
        if (lower.endsWith(".mp4")) return "video/mp4";
        if (lower.endsWith(".mkv")) return "video/x-matroska";
        if (lower.endsWith(".mp3")) return "audio/mpeg";
        if (lower.endsWith(".wav")) return "audio/wav";
        if (lower.endsWith(".pdf")) return "application/pdf";
        if (lower.endsWith(".txt") || lower.endsWith(".log") || lower.endsWith(".md")) return "text/plain; charset=utf-8";
        if (lower.endsWith(".json")) return "application/json; charset=utf-8";
        if (lower.endsWith(".apk")) return "application/vnd.android.package-archive";
        if (lower.endsWith(".zip")) return "application/zip";
        return "application/octet-stream";
    }

    public static JSONObject listDir(String rawPath) {
        JSONObject res = new JSONObject();
        try {
            File root = getRootDir();
            File dir = resolveSafePath(rawPath);
            if (dir == null || !dir.exists() || !dir.isDirectory()) {
                res.put("ok", false);
                res.put("error", "Directory unavailable or access not granted");
                return res;
            }

            File[] children = dir.listFiles();
            JSONArray entries = new JSONArray();
            if (children != null) {
                Arrays.sort(children, (a, b) -> {
                    if (a.isDirectory() != b.isDirectory()) {
                        return a.isDirectory() ? -1 : 1;
                    }
                    return a.getName().compareToIgnoreCase(b.getName());
                });
                for (File child : children) {
                    if (child.isHidden() && child.getName().startsWith(".")) continue;
                    JSONObject item = new JSONObject();
                    boolean isDir = child.isDirectory();
                    item.put("name", child.getName());
                    item.put("path", child.getAbsolutePath());
                    item.put("is_dir", isDir);
                    item.put("size", isDir ? 0L : child.length());
                    item.put("mtime", child.lastModified());
                    item.put("mime", isDir ? "inode/directory" : guessMime(child.getName()));
                    entries.put(item);
                    if (entries.length() >= 800) break;
                }
            }

            JSONArray shortcuts = new JSONArray();
            String[] quickNames = { "Download", "DCIM", "DCIM/Camera", "Pictures", "Documents", "Music", "Movies" };
            JSONObject rootSc = new JSONObject();
            rootSc.put("label", "Internal Storage");
            rootSc.put("path", root.getAbsolutePath());
            shortcuts.put(rootSc);
            for (String qn : quickNames) {
                File qf = new File(root, qn);
                if (qf.exists() && qf.isDirectory()) {
                    JSONObject sc = new JSONObject();
                    sc.put("label", qn.contains("/") ? qn.substring(qn.indexOf('/') + 1) : qn);
                    sc.put("path", qf.getAbsolutePath());
                    shortcuts.put(sc);
                }
            }

            String parent = null;
            if (!dir.getCanonicalPath().equals(root.getCanonicalPath()) && dir.getParentFile() != null) {
                parent = dir.getParentFile().getAbsolutePath();
            }

            res.put("ok", true);
            res.put("path", dir.getAbsolutePath());
            res.put("rel", toRelativeDisplay(dir));
            res.put("parent", parent != null ? parent : "");
            res.put("entries", entries);
            res.put("shortcuts", shortcuts);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject makeDir(String parentPath, String folderName) {
        JSONObject res = new JSONObject();
        try {
            File parent = resolveSafePath(parentPath);
            if (parent == null || !parent.isDirectory()) {
                res.put("ok", false);
                res.put("error", "Invalid parent folder");
                return res;
            }
            String clean = sanitizeFilename(folderName);
            File target = new File(parent, clean);
            if (target.exists()) {
                res.put("ok", false);
                res.put("error", "Folder already exists");
                return res;
            }
            boolean ok = target.mkdir();
            res.put("ok", ok);
            if (ok) res.put("path", target.getAbsolutePath());
            else res.put("error", "Failed to create folder");
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject renamePath(String rawPath, String newName) {
        JSONObject res = new JSONObject();
        try {
            File target = resolveSafePath(rawPath);
            File root = getRootDir();
            if (target == null || !target.exists() || target.getCanonicalPath().equals(root.getCanonicalPath())) {
                res.put("ok", false);
                res.put("error", "Cannot rename target");
                return res;
            }
            String clean = sanitizeFilename(newName);
            File dest = new File(target.getParentFile(), clean);
            if (dest.exists()) {
                res.put("ok", false);
                res.put("error", "A file or folder with that name already exists");
                return res;
            }
            boolean ok = target.renameTo(dest);
            res.put("ok", ok);
            if (ok) res.put("path", dest.getAbsolutePath());
            else res.put("error", "Rename failed");
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    private static boolean deleteRecursive(File f) {
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) {
                    if (!deleteRecursive(c)) return false;
                }
            }
        }
        return f.delete();
    }

    public static JSONObject deletePath(String rawPath) {
        JSONObject res = new JSONObject();
        try {
            File target = resolveSafePath(rawPath);
            File root = getRootDir();
            if (target == null || !target.exists() || target.getCanonicalPath().equals(root.getCanonicalPath())) {
                res.put("ok", false);
                res.put("error", "Cannot delete root or missing file");
                return res;
            }
            boolean ok = deleteRecursive(target);
            res.put("ok", ok);
            if (!ok) res.put("error", "Delete failed");
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static File uniqueTargetFile(File dir, String desiredName) {
        String clean = sanitizeFilename(desiredName);
        File candidate = new File(dir, clean);
        if (!candidate.exists()) return candidate;
        int dot = clean.lastIndexOf('.');
        String stem = dot > 0 ? clean.substring(0, dot) : clean;
        String ext = dot > 0 ? clean.substring(dot) : "";
        for (int i = 1; i < 1000; i++) {
            File next = new File(dir, stem + " (" + i + ")" + ext);
            if (!next.exists()) return next;
        }
        return new File(dir, stem + "_" + System.currentTimeMillis() + ext);
    }

    public static JSONObject saveStreamToDir(
            String dirPath,
            String fileName,
            byte[] initialChunk,
            int initialLen,
            InputStream bodyStream,
            long contentLength
    ) {
        JSONObject res = new JSONObject();
        try {
            File dir = resolveSafePath(dirPath);
            if (dir == null || !dir.isDirectory()) {
                res.put("ok", false);
                res.put("error", "Destination folder invalid or inaccessible");
                return res;
            }
            File outFile = uniqueTargetFile(dir, fileName);
            long written = 0L;
            try (FileOutputStream fos = new FileOutputStream(outFile)) {
                if (initialLen > 0) {
                    int take = contentLength >= 0 ? (int) Math.min(initialLen, contentLength) : initialLen;
                    fos.write(initialChunk, 0, take);
                    written += take;
                }
                byte[] buf = new byte[65536];
                while (contentLength < 0 || written < contentLength) {
                    int maxRead = contentLength >= 0
                            ? (int) Math.min(buf.length, contentLength - written)
                            : buf.length;
                    int r = bodyStream.read(buf, 0, maxRead);
                    if (r < 0) break;
                    fos.write(buf, 0, r);
                    written += r;
                }
            }
            res.put("ok", true);
            res.put("path", outFile.getAbsolutePath());
            res.put("name", outFile.getName());
            res.put("size", written);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static byte[] readFileSlice(File file, long offset, int length) throws IOException {
        byte[] buf = new byte[length];
        try (FileInputStream fis = new FileInputStream(file)) {
            if (offset > 0) {
                long skipped = fis.skip(offset);
                while (skipped < offset) {
                    long s = fis.skip(offset - skipped);
                    if (s <= 0) break;
                    skipped += s;
                }
            }
            int read = 0;
            while (read < length) {
                int r = fis.read(buf, read, length - read);
                if (r < 0) break;
                read += r;
            }
            if (read == length) return buf;
            return Arrays.copyOf(buf, read);
        }
    }
}
