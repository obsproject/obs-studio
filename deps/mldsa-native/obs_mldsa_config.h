#ifndef OBS_MLDSA_CONFIG_H
#define OBS_MLDSA_CONFIG_H

/* Build ML-DSA-87 */
#define MLD_CONFIG_PARAMETER_SET 87

/* We only need to verify signatures */
#define MLD_CONFIG_NO_KEYPAIR_API
#define MLD_CONFIG_NO_SIGN_API

/* Keep internal APIs static */
#define MLD_CONFIG_INTERNAL_API_QUALIFIER static

/* Must be set if using our own mldsa_config.h */
#define MLD_CONFIG_NAMESPACE_PREFIX mldsa

#endif
