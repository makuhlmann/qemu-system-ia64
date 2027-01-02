ia64_ss = ss.source_set()
ia64_ss.add(when: 'CONFIG_IA64_VPC', if_true: files(
  'ia64_base.c',
  'ia64_460gx.c',
  'sdv.c',
  'longspeak.c',
  'longspeak_pdh.c',
  'longspeak_bmc.c',
  'longspeak_rtc.c',
  'ia64_pci.c',
  'ia64_iosapic.c',
  'ia64_agp.c',
  'ia64_sba.c',
  'ia64_lba.c',
  'ia64_mercury.c',
  'ia64_expander.c',
  'ia64_460gx_identity.c',
  'ia64_460gx_ihpc.c',
  'ia64_i2000_hwmon.c',
  'sdv_pirom.c',
))
hw_arch += {'ia64': ia64_ss}
