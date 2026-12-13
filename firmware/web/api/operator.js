import {cloud} from '../lib/vercel.js';

export default {fetch: request => cloud(request, 'operator')};
