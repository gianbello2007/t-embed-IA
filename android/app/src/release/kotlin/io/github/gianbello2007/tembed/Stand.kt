package io.github.gianbello2007.tembed

import android.content.Intent
import io.github.gianbello2007.tembed.protocol.Link

/** Only the test build accepts something in the place of the Bluetooth. */
@Suppress("UNUSED_PARAMETER")
fun standFrom(intent: Intent): (suspend () -> Link)? = null
