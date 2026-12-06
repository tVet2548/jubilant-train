package com.hypervm.service

import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.PixelFormat
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.IBinder
import android.view.Gravity
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.app.NotificationCompat
import com.hypervm.MainActivity
import com.hypervm.R
import com.hypervm.core.NativeEngine

class FloatingVmService : Service() {

    companion object {
        const val ACTION_SHOW_BALL = "com.hypervm.action.SHOW_BALL"
        const val ACTION_SHOW_MINI_WINDOW = "com.hypervm.action.SHOW_MINI_WINDOW"
        const val ACTION_HIDE_ALL = "com.hypervm.action.HIDE_ALL"
        const val EXTRA_OPACITY = "opacity"
        private const val CHANNEL_ID = "hypervm_floating_channel"
        private const val NOTIF_ID = 1042
    }

    private lateinit var windowManager: WindowManager
    private var ballView: View? = null
    private var miniWindowView: View? = null
    private var ballOpacity: Float = 0.85f

    override fun onCreate() {
        super.onCreate()
        windowManager = getSystemService(Context.WINDOW_SERVICE) as WindowManager
        createNotificationChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        ballOpacity = intent?.getFloatExtra(EXTRA_OPACITY, 0.85f) ?: ballOpacity
        startForeground(NOTIF_ID, buildNotification())

        when (intent?.action) {
            ACTION_SHOW_MINI_WINDOW -> {
                removeBall()
                showMiniWindow()
            }
            ACTION_HIDE_ALL -> {
                removeMiniWindow()
                removeBall()
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
            }
            else -> {
                removeMiniWindow()
                showFloatingBall()
            }
        }
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        removeMiniWindow()
        removeBall()
        super.onDestroy()
    }

    private fun overlayLayoutType(): Int {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        } else {
            @Suppress("DEPRECATION")
            WindowManager.LayoutParams.TYPE_PHONE
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun showFloatingBall() {
        if (ballView != null) {
            ballView?.alpha = ballOpacity
            return
        }
        val sizePx = (54 * resources.displayMetrics.density).toInt()
        val params = WindowManager.LayoutParams(
            sizePx,
            sizePx,
            overlayLayoutType(),
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE,
            PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = 24
            y = 320
        }

        val ball = TextView(this).apply {
            text = "HV"
            textSize = 15f
            setTextColor(Color.WHITE)
            gravity = Gravity.CENTER
            alpha = ballOpacity
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(Color.parseColor("#CC2B68FF"))
                setStroke(3, Color.parseColor("#88FFFFFF"))
            }
        }

        var downX = 0f
        var downY = 0f
        var startX = 0
        var startY = 0
        var moved = false

        ball.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    downX = event.rawX
                    downY = event.rawY
                    startX = params.x
                    startY = params.y
                    moved = false
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (event.rawX - downX).toInt()
                    val dy = (event.rawY - downY).toInt()
                    if (kotlin.math.abs(dx) > 8 || kotlin.math.abs(dy) > 8) moved = true
                    params.x = startX + dx
                    params.y = startY + dy
                    windowManager.updateViewLayout(ball, params)
                    true
                }
                MotionEvent.ACTION_UP -> {
                    if (!moved) {
                        val openIntent = Intent(this, MainActivity::class.java).apply {
                            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                            putExtra("open_vm_runner", true)
                        }
                        startActivity(openIntent)
                    }
                    true
                }
                else -> false
            }
        }

        ballView = ball
        windowManager.addView(ball, params)
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun showMiniWindow() {
        if (miniWindowView != null) return

        val density = resources.displayMetrics.density
        val winW = (240 * density).toInt()
        val winH = (430 * density).toInt()

        val params = WindowManager.LayoutParams(
            winW,
            winH,
            overlayLayoutType(),
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE,
            PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = 60
            y = 180
        }

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = GradientDrawable().apply {
                cornerRadius = 20 * density
                setColor(Color.parseColor("#E60D0E12"))
                setStroke((1.5f * density).toInt(), Color.parseColor("#662B68FF"))
            }
            clipToOutline = true
        }

        // Draggable title bar with Expand & Close buttons
        val titleBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((12 * density).toInt(), (6 * density).toInt(), (8 * density).toInt(), (6 * density).toInt())
            setBackgroundColor(Color.parseColor("#332B68FF"))
        }

        val title = TextView(this).apply {
            text = "HyperVM"
            textSize = 13f
            setTextColor(Color.WHITE)
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
        }

        val expandBtn = ImageButton(this).apply {
            setImageResource(android.R.drawable.ic_menu_crop)
            setBackgroundColor(Color.TRANSPARENT)
            setColorFilter(Color.WHITE)
            setOnClickListener {
                removeMiniWindow()
                val intent = Intent(this@FloatingVmService, MainActivity::class.java).apply {
                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                    putExtra("open_vm_runner", true)
                }
                startActivity(intent)
            }
        }

        val closeBtn = ImageButton(this).apply {
            setImageResource(android.R.drawable.ic_menu_close_clear_cancel)
            setBackgroundColor(Color.TRANSPARENT)
            setColorFilter(Color.WHITE)
            setOnClickListener {
                removeMiniWindow()
                showFloatingBall()
            }
        }

        titleBar.addView(title)
        titleBar.addView(expandBtn)
        titleBar.addView(closeBtn)

        var downX = 0f
        var downY = 0f
        var startX = 0
        var startY = 0
        titleBar.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    downX = event.rawX
                    downY = event.rawY
                    startX = params.x
                    startY = params.y
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    params.x = startX + (event.rawX - downX).toInt()
                    params.y = startY + (event.rawY - downY).toInt()
                    windowManager.updateViewLayout(root, params)
                    true
                }
                else -> false
            }
        }

        val surfaceContainer = FrameLayout(this).apply {
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                0,
                1f
            )
        }

        val surfaceView = SurfaceView(this).apply {
            holder.addCallback(object : SurfaceHolder.Callback {
                override fun surfaceCreated(holder: SurfaceHolder) {
                    NativeEngine.nativeAttachSurface(holder.surface)
                }

                override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                    NativeEngine.nativeAttachSurface(holder.surface)
                }

                override fun surfaceDestroyed(holder: SurfaceHolder) {
                    NativeEngine.nativeDetachSurface()
                }
            })
            setOnTouchListener { v, ev ->
                val action = ev.actionMasked
                val idx = ev.actionIndex
                val sx = ((ev.getX(idx) / v.width.coerceAtLeast(1)) * 720f).toInt()
                val sy = ((ev.getY(idx) / v.height.coerceAtLeast(1)) * 1440f).toInt()
                NativeEngine.nativeSendTouch(action, ev.getPointerId(idx), sx, sy, 64)
                true
            }
        }

        surfaceContainer.addView(surfaceView)
        root.addView(titleBar)
        root.addView(surfaceContainer)

        miniWindowView = root
        windowManager.addView(root, params)
    }

    private fun removeBall() {
        ballView?.let {
            runCatching { windowManager.removeView(it) }
            ballView = null
        }
    }

    private fun removeMiniWindow() {
        miniWindowView?.let {
            runCatching { windowManager.removeView(it) }
            miniWindowView = null
        }
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "HyperVM Floating Space",
                NotificationManager.IMPORTANCE_LOW
            )
            val nm = getSystemService(NotificationManager::class.java)
            nm.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(): Notification {
        val openIntent = Intent(this, MainActivity::class.java).apply {
            putExtra("open_vm_runner", true)
        }
        val pi = PendingIntent.getActivity(
            this,
            0,
            openIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.ic_dialog_info)
            .setContentTitle(getString(R.string.floating_notif_title))
            .setContentText(getString(R.string.floating_notif_text))
            .setContentIntent(pi)
            .setOngoing(true)
            .build()
    }
}
