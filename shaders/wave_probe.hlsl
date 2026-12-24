// Confirms that a [WaveSize(32)] pipeline really executes 32 lanes.
RWByteAddressBuffer g_Out : register(u1);

#if REQUIRE_WAVE32
[WaveSize(32)]
#endif
[numthreads(64, 1, 1)]
void main(uint tid : SV_GroupThreadID)
{
    g_Out.Store(tid * 4, WaveGetLaneCount());
}
