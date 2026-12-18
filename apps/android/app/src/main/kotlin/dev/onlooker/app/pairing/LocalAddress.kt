package dev.onlooker.app.pairing

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import java.net.Inet4Address

/**
 * The phone's IPv4 address on the local network, which the pairing code
 * carries. `changed` is called with the address, or null when the phone is
 * on no Wi-Fi network, each time it changes. Call close when done.
 */
class LocalAddress(context: Context, private val changed: (String?) -> Unit) : AutoCloseable {
    private val manager = context.getSystemService(ConnectivityManager::class.java)
    private val addresses = HashMap<Network, String>()

    private val callback = object : ConnectivityManager.NetworkCallback() {
        override fun onLinkPropertiesChanged(network: Network, properties: LinkProperties) {
            val address = properties.linkAddresses.map { it.address }
                .firstOrNull { it is Inet4Address && !it.isLoopbackAddress }?.hostAddress
            synchronized(addresses) {
                if (address == null) addresses.remove(network) else addresses[network] = address
            }
            tell()
        }

        override fun onLost(network: Network) {
            synchronized(addresses) { addresses.remove(network) }
            tell()
        }
    }

    init {
        // The headset is on the same Wi-Fi network: a mobile network's
        // address is no use to it.
        val wifi = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
        manager.registerNetworkCallback(wifi, callback)
    }

    private fun tell() = changed(synchronized(addresses) { addresses.values.firstOrNull() })

    override fun close() = manager.unregisterNetworkCallback(callback)
}
