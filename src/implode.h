/* implode.h
 * Copyright 2025 Daniela Petruzalek
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef IMPLODE_H
#define IMPLODE_H

#include <stddef.h>

/*
 * implode() compresses input data using the PKWare DCL Implode algorithm.
 *
 * infun:   Function to read input data
 * inhow:   Opaque pointer passed to infun
 * outfun:  Function to write output data
 * outhow:  Opaque pointer passed to outfun
 *
 * returns: 0 on success
 *          1 if input read error
 *          2 if output write error
 *          3 if memory allocation error
 */

typedef unsigned (*implode_in)(void *how, unsigned char **buf);
typedef int (*implode_out)(void *how, unsigned char *buf, unsigned len);

int implode(implode_in infun, void *inhow, implode_out outfun, void *outhow);

#endif
