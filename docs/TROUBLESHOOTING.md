# Troubleshooting

Use the safe default profile and one LED for initial diagnosis. Most failures are timer/DMA configuration or wiring, not the encoder.

## Quick checks

| Symptom | Check |
|---|---|
| No output | GPIO AF, ground, supply, Init called, DMA IRQ |
| First LED corrupt | Compare preload, compare values, GPIO AF, safe restart |
| Only first LED works | Active count, DMA request, reset slots |
| Wrong colours | API uses RGB; wire order is GRB |
| Last LED flickers | Increase reset slots; check supply and ground |
| Send hangs | DMA IRQ vector, handle, enable, timeout |
| Init enters Error_Handler | Count, timer clock/ARR/PSC, PWM mode, preload, exclusive channels |
| Hue functions missing | `WS2812_ENABLE_HUETORGB=1` |
| Runtime handles missing | `WS2812_ENABLE_RUNTIME_HANDLES=1` |

## Nothing lights

Check in this order:

1. `WS2812_Init(count)` runs after all CubeMX initialization.
2. The LED pin uses the timer channel alternate function.
3. The LED supply has power and shares ground with the MCU.
4. The timer produces 800 kHz.
5. `WS2812_Send()` returns.
6. The data pin shows PWM activity during Send.
7. The DMA interrupt reaches `HAL_DMA_IRQHandler()` with the selected handle.

Low-overhead profiles do not configure GPIO, DMA or NVIC. Test with the safe profile if unsure.

## First LED has a wrong colour or pulse

- Enable compare preload.
- Verify PSC, ARR and compare values.
- Use the correct timer channel.
- Disable fast mode and OCxREF clear.
- Disable slave mode and external clock.
- Enable safe restart if a transfer may have been interrupted.
- Check data-line grounding and ringing.

## Later LEDs do not update

- Confirm the active count matches the physical chain.
- Confirm the DMA request is the timer update event, not a CCx request.
- Confirm `WS2812_USE_BYTE_DMA` matches the DMA memory size.
- Confirm reset slots are long enough for the strip.
- Confirm the DMA buffer is not modified by another context.

After a count change, set all active LEDs if a complete frame is required:

```c
WS2812_Init(count);
for (uint8_t i = 0; i < count; i++)
{
    WS2812_SetLED(i, 0, 0, 0);
}
WS2812_Send();
```

## Red and green are swapped

The API already takes RGB and converts to GRB:

```c
WS2812_SetLED(0, red, green, blue);
```

Do not swap the arguments. If the strip is not GRB, this driver’s fixed WS2812B encoding is not compatible without a code change.

## Send never returns

The DMA completion interrupt is not reaching the driver.

C0 / G0 Channel1:

```c
void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);   /* hdma_tim3_up on G0 */
}
```

G0 Channel7:

```c
void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}
```

Also check:

- DMA interrupt enabled
- correct handle passed
- interrupts not masked
- selected DMA handle installed by `HAL_DMA_IRQHandler`
- runtime handle build configured the IRQ itself

To diagnose a missing IRQ, enable:

```text
WS2812_SEND_TIMEOUT_MARGIN_MS=2
```

Timeout requires a running `HAL_GetTick()`.

## Init enters Error_Handler

### Count

- Count is 0.
- Count exceeds `WS2812_MAX_LEDS`.
- A fixed-count build received a different count.

### Timer

- Wrong instance or channel.
- ARR/PSC do not produce 800 kHz.
- Compare duty is outside the valid range.
- Compare preload is disabled.
- PWM mode is not mode 1.
- Fast mode, OCxREF clear, slave mode, external clock, OPM or UDIS is enabled.
- Another channel or update-DMA user is active.

### DMA

- DMA initialization failed.
- Runtime handles were null or uninitialized.

### GPIO

- `WS2812B_GPIO_Port`, `WS2812B_Pin` or `WS2812_GPIO_AF` is wrong.
- Safe profile tries to configure a pin that does not exist.

## Runtime handles

Call `WS2812_InitWithHandles()` before `WS2812_Init(count)` in a runtime-handle build.

The application must provide:

- 800 kHz timer configuration
- PWM mode 1, active high, compare preload
- timer update DMA request
- correct DMA sizes and normal mode
- GPIO alternate function
- DMA clock and IRQ

`InitWithHandles()` does not call `HAL_DMA_Init`, `HAL_GPIO_Init` or enable NVIC.

## DMA transfer error

Check:

- DMA request belongs to the selected timer update event.
- Memory/peripheral sizes match byte or halfword mode.
- Source and destination alignment are valid.
- DMA channel is not used by another peripheral.
- Transfer length fits the DMA counter.

## Too much RAM or flash

- Reduce `WS2812_MAX_LEDS`.
- Use byte DMA if the hardware supports zero-extension.
- Use a smaller profile.
- Disable Hue and legacy helpers.
- Avoid the nibble encoder unless CPU time matters.
- Consider LTO as a whole-project change.

## Flicker or brownout

- Use a supply sized for the chain current.
- Connect grounds securely.
- Add bulk capacitance near the strip.
- Add power injection on long strips.
- Keep data wiring short.
- Level-shift 3.3 V data for a 5 V strip if needed.
- Keep the selected timer exclusive.

## Frequently asked

### Does Send need a reset delay afterward?

No. Reset slots are in the DMA frame.

### Is Send asynchronous?

No. It waits for DMA completion.

### Can Send run in an interrupt?

No.

### Can Send and SetLED run in different contexts?

No. Use one owner context.

### Does Send retransmit an unchanged frame?

Yes. It skips re-encoding by default, not transmission.

### Can I share TIM3?

No.

### Is RGBW supported?

No. This driver is three bytes per LED.

### Does Init call MX_TIM3_Init?

No. The application initializes the timer.
