import android.graphics.SurfaceTexture; import android.media.*; import android.opengl.*; import android.os.*; import android.view.Surface;
import java.io.*; import java.nio.*; import java.util.concurrent.*;
/** Tex FILE.ivf OUT.rgba PICTURE [fps]: decodes AV1 into a texture, as an app does that draws video itself, and saves what the app gets for one picture. */
public class Tex {
  public static void main(String[] a) throws Exception {
    if (Looper.getMainLooper() == null) Looper.prepareMainLooper();
    DataInputStream in = new DataInputStream(new BufferedInputStream(new FileInputStream(a[0]))); byte[] h = new byte[32]; in.readFully(h);
    ByteBuffer hb = ByteBuffer.wrap(h).order(ByteOrder.LITTLE_ENDIAN); int w = hb.getShort(12), ht = hb.getShort(14), want = Integer.parseInt(a[2]);
    EGLDisplay d = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY); int[] v = new int[2]; EGL14.eglInitialize(d, v, 0, v, 1);
    EGLConfig[] c = new EGLConfig[1]; int[] n = new int[1];
    EGL14.eglChooseConfig(d, new int[]{EGL14.EGL_RED_SIZE,8,EGL14.EGL_GREEN_SIZE,8,EGL14.EGL_BLUE_SIZE,8,EGL14.EGL_ALPHA_SIZE,8,EGL14.EGL_RENDERABLE_TYPE,4,EGL14.EGL_SURFACE_TYPE,1,EGL14.EGL_NONE},0,c,0,1,n,0);
    EGLContext x = EGL14.eglCreateContext(d,c[0],EGL14.EGL_NO_CONTEXT,new int[]{EGL14.EGL_CONTEXT_CLIENT_VERSION,2,EGL14.EGL_NONE},0);
    EGLSurface s = EGL14.eglCreatePbufferSurface(d,c[0],new int[]{EGL14.EGL_WIDTH,w,EGL14.EGL_HEIGHT,ht,EGL14.EGL_NONE},0); EGL14.eglMakeCurrent(d,s,s,x);
    int[] t = new int[1]; GLES20.glGenTextures(1,t,0); SurfaceTexture st = new SurfaceTexture(t[0]); st.setDefaultBufferSize(w,ht);
    final Semaphore got = new Semaphore(0); HandlerThread th = new HandlerThread("t"); th.start(); st.setOnFrameAvailableListener(q -> got.release(), new Handler(th.getLooper()));
    MediaCodec m = MediaCodec.createDecoderByType("video/av01"); MediaFormat f = MediaFormat.createVideoFormat("video/av01", w, ht); m.configure(f, new Surface(st), null, 0); m.start();
    System.out.println(m.getName() + " " + w + "x" + ht); int shown = 0, sent = 0, late = 0; boolean end = false; MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo(); long t0 = SystemClock.elapsedRealtime();
    while (shown <= want && SystemClock.elapsedRealtime() - t0 < 25000) {
      int i = end ? -1 : m.dequeueInputBuffer(5000);
      if (i >= 0) { byte[] fh = new byte[12]; try { in.readFully(fh); byte[] p = new byte[ByteBuffer.wrap(fh).order(ByteOrder.LITTLE_ENDIAN).getInt(0)]; in.readFully(p); m.getInputBuffer(i).put(p); m.queueInputBuffer(i,0,p.length,sent++*41708L,0); }
        catch (EOFException e) { m.queueInputBuffer(i,0,0,0,MediaCodec.BUFFER_FLAG_END_OF_STREAM); end = true; } }
      int o = m.dequeueOutputBuffer(bi, 5000); if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) System.out.println("format " + m.getOutputFormat());
      if (o >= 0) { m.releaseOutputBuffer(o, true); if (got.tryAcquire(500, TimeUnit.MILLISECONDS)) st.updateTexImage(); else late++; shown++; } }
    System.out.println("sent " + sent + " shown " + shown + " not arrived " + late + " time stamp of the last " + st.getTimestamp()/41708000L);
    int p = GLES20.glCreateProgram(); String[] src = {"attribute vec2 q; uniform mat4 m; varying vec2 c; void main(){ gl_Position=vec4(q*2.0-1.0,0,1); c=(m*vec4(q.x,1.0-q.y,0,1)).xy; }",
      "#extension GL_OES_EGL_image_external : require\nprecision highp float; varying vec2 c; uniform samplerExternalOES s; void main(){ gl_FragColor=texture2D(s,c); }"}; int[] kind = {GLES20.GL_VERTEX_SHADER, GLES20.GL_FRAGMENT_SHADER};
    for (int k = 0; k < 2; k++) { int sh = GLES20.glCreateShader(kind[k]); GLES20.glShaderSource(sh, src[k]); GLES20.glCompileShader(sh); String l = GLES20.glGetShaderInfoLog(sh); if (l.length() > 0) System.out.println(l); GLES20.glAttachShader(p, sh); }
    GLES20.glLinkProgram(p); GLES20.glUseProgram(p); float[] mat = new float[16]; st.getTransformMatrix(mat); System.out.println("matrix " + mat[0] + " " + mat[5] + " " + mat[12] + " " + mat[13]); GLES20.glUniformMatrix4fv(GLES20.glGetUniformLocation(p,"m"),1,false,mat,0);
    GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_NEAREST); GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_NEAREST);
    FloatBuffer q = ByteBuffer.allocateDirect(32).order(ByteOrder.nativeOrder()).asFloatBuffer(); q.put(new float[]{0,0,1,0,0,1,1,1}).position(0); int at = GLES20.glGetAttribLocation(p,"q"); GLES20.glEnableVertexAttribArray(at); GLES20.glVertexAttribPointer(at,2,GLES20.GL_FLOAT,false,0,q);
    GLES20.glViewport(0,0,w,ht); GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP,0,4); ByteBuffer out = ByteBuffer.allocateDirect(w*ht*4); GLES20.glReadPixels(0,0,w,ht,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,out); System.out.println("gl " + GLES20.glGetError());
    try (FileOutputStream fo = new FileOutputStream(a[1])) { fo.getChannel().write(out); } m.stop(); m.release(); System.out.println("done"); System.exit(0);
  } }
